/*
 * Copyright (C) 2026 hxreborn
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 *
 * Additional term under GPLv3 Section 7(b): When conveying this material
 * or modified versions, preserve this notice and credit hxreborn for this
 * material in any Appropriate Legal Notices displayed by works containing it.
 */
#include "Redirects.h"

#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <limits>
#include <thread>

namespace {

constexpr char LOG_TAG[] = "hxCandyCrush";
#if CANDY_CRUSH_SODA
constexpr char GAME_LIBRARY[] = "libstritz.so";
constexpr uintptr_t UNLOCK_SLOT = 0x60;
#else
constexpr char GAME_LIBRARY[] = "libcandycrushsaga.so";
constexpr uintptr_t UNLOCK_SLOT = 0x18;
#endif
constexpr uintptr_t BUILD_ID_OFFSET = 0x2e0;
constexpr jint UNLOCK_SLOTS = 1;
constexpr jint ADD_MOVES = 2;
constexpr int EXTRA_MOVES = 105;
std::atomic<uintptr_t> activeBase{0};

struct UnlockGetter {
    uintptr_t vtable;
    uintptr_t method;
};

#if CANDY_CRUSH_SODA
constexpr std::array<UnlockGetter, 1> OLD_UNLOCK_GETTERS = {{
    {0x4f07c60, 0x2d7bc3c},
}};
constexpr std::array<UnlockGetter, 1> NEW_UNLOCK_GETTERS = {{
    {0x50a0ab0, 0x2e74600},
}};
#else
constexpr std::array<UnlockGetter, 13> OLD_UNLOCK_GETTERS = {{
    {0x4ccf5e8, 0x21d1c94},
    {0x4ccf668, 0x21d1fd4},
    {0x4ccf6e8, 0x21d231c},
    {0x4ccf768, 0x21d265c},
    {0x4ccf7e8, 0x21d299c},
    {0x4ccf868, 0x21d2ce4},
    {0x4ccf8e8, 0x21d3024},
    {0x4ccf968, 0x21d336c},
    {0x4ccf9e8, 0x21d36b4},
    {0x4ccfa68, 0x21d39f4},
    {0x4ccfae8, 0x21d3cb0},
    {0x4ccfb80, 0x21d3cb0},
    {0x4ccfc00, 0x21d3ff0},
}};
constexpr std::array<UnlockGetter, 13> NEW_UNLOCK_GETTERS = {{
    {0x4e2ba58, 0x2266ba8},
    {0x4e2bad8, 0x2266ee8},
    {0x4e2bb58, 0x2267230},
    {0x4e2bbd8, 0x2267570},
    {0x4e2bc58, 0x22678b0},
    {0x4e2bcd8, 0x2267bf8},
    {0x4e2bd58, 0x2267f38},
    {0x4e2bdd8, 0x2268280},
    {0x4e2be58, 0x22685c8},
    {0x4e2bed8, 0x2268908},
    {0x4e2bf58, 0x2268bc4},
    {0x4e2bff0, 0x2268bc4},
    {0x4e2c070, 0x2268f04},
}};
// 1.342.2.4 (arm64) — derived from the official APK; see
// preserve/PROFILE-1.342.md. Every value measured, none guessed.
constexpr std::array<UnlockGetter, 13> V13422_UNLOCK_GETTERS = {{
    {0x5717498, 0x2584138},
    {0x5717518, 0x2584478},
    {0x5717598, 0x25847c0},
    {0x5717618, 0x2584b00},
    {0x5717698, 0x2584e40},
    {0x5717718, 0x2585188},
    {0x5717798, 0x25854c8},
    {0x5717818, 0x2585810},
    {0x5717898, 0x2585b58},
    {0x5717918, 0x2585e98},
    {0x5717998, 0x2586154},
    {0x5717a30, 0x2586154},
    {0x5717ab0, 0x2586494},
}};
#endif

struct GameProfile {
    size_t librarySize;
    std::array<uint8_t, 20> buildId;
    size_t buildIdSize;
    std::array<uintptr_t, 3> segmentAddresses;
    std::array<uintptr_t, 3> segmentSizes;
    const UnlockGetter *unlockGetters;
    size_t unlockGetterCount;
    uintptr_t moveLimitSlot;
    uintptr_t moveLimitGetter;
    uintptr_t moveLimitSetter;
    uintptr_t trackerMoveLimitReturn;
    uintptr_t initializeMoves;
    uintptr_t adjustMoves;
    uintptr_t storeMoves;
    uintptr_t displayMoves;
    uintptr_t adjustDisplay;
    uintptr_t finishDisplay;
    // Unlock All Levels (Saga only; 0 for Soda): CProgress vtable slot 4
    // is the level-unlock check (bool, takes a level GUID, returns
    // whether the level's ordinal is within the unlocked range).
    // levelUnlockSlot is the vtable slot address; levelUnlockFunction is
    // the function expected there (replaced by `unlocked`, always true).
    uintptr_t levelUnlockSlot;
    uintptr_t levelUnlockFunction;
};

#if CANDY_CRUSH_SODA
constexpr std::array<GameProfile, 2> GAME_PROFILES = {{
    {
        84765280,
        {0x45, 0x5f, 0x62, 0x63, 0x0a, 0x53, 0xc9, 0x01, 0x04, 0x2a,
                0x2f, 0x87, 0x86, 0x61, 0xff, 0x78, 0xf7, 0x0d, 0x95, 0x9c},
        20,
        {0, 0x4dda4c0, 0x50d2490},
        {0x4dd64c0, 0x2f4b40, 0x1eff00},
        OLD_UNLOCK_GETTERS.data(),
        OLD_UNLOCK_GETTERS.size(),
        0, 0, 0, 0,
        0x32a8d28, 0x7889b0, 0x1a95334, 0x27c04a0, 0x4dcde74, 0x4dcdeb4,
        0, 0,
    },
    {
        86468992,
        {0x90, 0x19, 0xe5, 0x41, 0x42, 0xdf, 0x50, 0xa0, 0xac, 0xfe,
                0x31, 0xf7, 0x0e, 0x0c, 0x82, 0xf5, 0x6a, 0x64, 0x16, 0xf1},
        20,
        {0, 0x4f6b130, 0x5272350},
        {0x4f67130, 0x303ed0, 0x1ea380},
        NEW_UNLOCK_GETTERS.data(),
        NEW_UNLOCK_GETTERS.size(),
        0, 0, 0, 0,
        0x3407e9c, 0x7af8b0, 0x1b40664, 0x289f104, 0x4f5eb04, 0x4f5eb44,
        0, 0,
    },
}};
#else
constexpr std::array<GameProfile, 3> GAME_PROFILES = {{
    {
        83963536,
        {0x85, 0x26, 0x5c, 0x8b, 0xa4, 0x5b, 0x0b, 0x97,
                0x9b, 0x90, 0xf7, 0xa0, 0xc4, 0x5c, 0x58, 0x0b},
        16,
        {0, 0x4c80000, 0x500b920},
        {0x4c7d930, 0x388000, 0x1adc98},
        OLD_UNLOCK_GETTERS.data(),
        OLD_UNLOCK_GETTERS.size(),
        0x4e26a00, 0x31bb6e0, 0x31bb758, 0x324a5ec,
        0, 0, 0, 0, 0, 0,
        0x4e3aa38, 0x330a930,
    },
    {
        85487344,
        {0xf7, 0x69, 0x5d, 0xd5, 0xa2, 0xed, 0xfe, 0xf3,
                0xb7, 0xdd, 0xd6, 0x2e, 0x00, 0xbb, 0x27, 0x4e},
        16,
        {0, 0x4ddc000, 0x517f7d0},
        {0x4dd9860, 0x3a0000, 0x1b1a28},
        NEW_UNLOCK_GETTERS.data(),
        NEW_UNLOCK_GETTERS.size(),
        0x4f82898, 0x3243b5c, 0x3243bd4, 0x32d1c04,
        0, 0, 0, 0, 0, 0,
        0x4f96a40, 0x339712c,
    },
    {
        95110496,
        {0xb3, 0xdc, 0x84, 0xb5, 0x80, 0x7b, 0x41, 0x80,
                0x1f, 0xe0, 0x04, 0x29, 0xf1, 0x23, 0xeb, 0xc7},
        16,
        {0, 0x56c4000, 0x5aa1940},
        {0x56c27a0, 0x3dc000, 0x1f6ff8},
        V13422_UNLOCK_GETTERS.data(),
        V13422_UNLOCK_GETTERS.size(),
        0x589d250, 0x3a821d0, 0x3a82248, 0x3b62408,
        0, 0, 0, 0, 0, 0,
        0x58b5a90, 0x3c1f504,
    },
}};
#endif

std::atomic<const GameProfile *> activeProfile{nullptr};

bool unlocked(const void *, const void *) {
    return true;
}

bool segmentsMatch(uintptr_t base, const GameProfile &profile) {
    struct Check {
        uintptr_t base;
        const GameProfile *profile;
        bool matches;
    } check = {base, &profile, false};
    dl_iterate_phdr([](dl_phdr_info *info, size_t, void *data) {
        auto &check = *static_cast<Check *>(data);
        if (info->dlpi_addr != check.base) return 0;
        constexpr std::array<uint32_t, 3> flags = {PF_R | PF_X, PF_R | PF_W, PF_R | PF_W};
        size_t count = 0;
        for (size_t index = 0; index < info->dlpi_phnum; index++) {
            const auto &header = info->dlpi_phdr[index];
            if (header.p_type != PT_LOAD) continue;
            if (count >= check.profile->segmentAddresses.size()
                    || header.p_vaddr != check.profile->segmentAddresses[count]
                    || header.p_memsz != check.profile->segmentSizes[count]
                    || header.p_flags != flags[count]) return 1;
            count++;
        }
        check.matches = count == check.profile->segmentAddresses.size();
        return 1;
    }, &check);
    return check.matches;
}

#if !CANDY_CRUSH_SODA
// Patch-drawn "+105" overlay (Saga only). The game's own ExtraMoves popup
// is tied to its online grant system, so it can never fire reliably - the
// v1.3.0 grant flow (setup/HUD-Load/observer hooks + ApplyMoves) produced
// NO popup in 3 levels (8620/8621/8622) and is removed entirely. The patch
// draws its own overlay instead: a JNI upcall to
// GameModifiers.showExtraMovesPopup(int), which posts a game-style "+105"
// popup to the UI thread - no game hooks, so it shows every level, offline
// and online. The moves are added with a delayed setter write, so the
// sequence is base -> overlay -> base+105, exactly what the user asked for.
// v1.3.1 IN-GAME PROOF (level 8633, 2026-12-12 11:19 IST): base 16 ->
// overlay -> counter 122 = 16+105+1 game award. The delayed setter write
// DOES update the displayed counter - the open question is answered YES.
// v1.3.1 complaint: the animation is not exactly like the game's +1 popup
// (level 8633 video frames in preserve/popup/frames-v131). The v1.3.1
// starburst fired immediately at moveLimit (over the loading screen), wrong
// shape (starburst, not the +1's right-pointing arrow), wrong position
// (centred, not the right side of the board at ~44% height), no sparkles,
// and the counter jumped 1.2 s later. v1.3.2 fixes all of it: the overlay
// is a yellow right-pointing arrow with "+105" in white bold text with a
// red/orange outline plus twinkling pink/white sparkles, on the right side
// of the board at ~44% height, and the timing moved into the delayed
// thread - sleep ~1200 ms (board just visible; in the video moveLimit fired
// ~2.25 s and the board was visible ~3.38 s) -> show the overlay -> sleep
// ~300 ms -> write base+105 through the setter, so the counter ticks WITH
// the popup, mirroring the game's PlayAnimation -> ApplyMoves order.
// v1.3.2 complaint (level 8635 screenshot, 2026-12-12 11:38 IST): the arrow
// was FAR too big (~34% of the screen, cut off at the right edge) and
// overlapped the big intro candy bag instead of popping out from it. The
// user's pick: "Beech wali badi candy se pop out ho". Before v1.3.3 the
// game's own code was read (POPUP-APPCODE.md): PlayAnimation has NO
// position argument - the +1 appears at a FIXED scene-defined spot with an
// ELASTIC scale pop (0.01 -> 1.0 in 75 ms), sparkles at ~0.55-0.65 s, a
// SHRINK disappear at 2.6 s, and the counter ticks only AFTER the popup
// disappears (AddExtraMoves at timeline end, 3.3 s). It never pops out
// from any candy and never travels. v1.3.3 therefore uses the game's real
// mechanism for the pop itself (elastic scale, dark-red digit outline,
// sparkles, shrink disappear, add after the popup is gone) and honours the
// user's pick for the origin: the arrow starts tiny at the board centre
// (~50% width, ~44% height, where the big candy is) and pops + slides to
// the right side (~73% width). The centre-origin travel is the user's
// requested interpretation, NOT the game's mechanism. The overlay is also
// much smaller (~180 dp, ~20% of the screen for "+105") and fully
// on-screen. The delayed thread now sleeps ~1200 ms -> show the overlay
// -> sleep ~1500 ms (overlay is gone by ~1350 ms) -> write base+105, so
// the counter ticks after the popup disappears, like the game.
// JNI bridge, saved once in the JNI activate() wrapper (which has a
// JNIEnv*). FindClass/GlobalRef must happen there - from the game thread
// the class-loader context is wrong, so only the global ref + method ID
// saved during activate() are used from moveLimit and the delayed thread.
std::atomic<JavaVM *> g_javaVm{nullptr};
std::atomic<jclass> g_modifiersClass{nullptr};
std::atomic<jmethodID> g_showPopupMethod{nullptr};
// Overlay state: the GameState pointer is the level identity.
std::atomic<void *> g_lastGameState{nullptr};
std::atomic<bool> g_overlayShownThisLevel{false};

// Shows the patch's own "+105" overlay via
// GameModifiers.showExtraMovesPopup. Attaches the calling thread to the JVM
// if needed; a thread that was already attached is left attached. Returns
// false on any failure (caller still applies the add - bonus never lost).
bool showOverlayPopup() {
    JavaVM *vm = g_javaVm.load();
    jclass clazz = g_modifiersClass.load();
    jmethodID method = g_showPopupMethod.load();
    if (vm == nullptr || clazz == nullptr || method == nullptr) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Extra moves overlay skipped: JNI bridge not ready");
        return false;
    }
    JNIEnv *env = nullptr;
    const jint getEnvResult = vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6);
    bool attachedHere = false;
    if (getEnvResult == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK || env == nullptr) {
            __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Extra moves overlay skipped: attach failed");
            return false;
        }
        attachedHere = true;
    } else if (getEnvResult != JNI_OK) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Extra moves overlay skipped: GetEnv failed");
        return false;
    }
    env->CallStaticVoidMethod(clazz, method, EXTRA_MOVES);
    bool ok = true;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Extra moves overlay skipped: Java exception");
        ok = false;
    }
    if (attachedHere) vm->DetachCurrentThread();
    if (ok) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Extra moves overlay shown");
    return ok;
}

// Runs on a detached thread: waits ~1200 ms so the board is visible, shows
// the patch's own "+105" overlay, waits ~1500 ms so the popup has finished
// (pop ~350 ms + hold ~700 ms + shrink ~300 ms = ~1350 ms) and is gone,
// then writes base+105 through the setter so the counter ticks AFTER the
// popup disappears - like the game's AddExtraMoves at timeline end (see
// POPUP-APPCODE.md). If the overlay fails to show (Activity gone), the
// setter write still happens - bonus preserved, just no popup. Skips
// everything if a new level has started (new GameState pointer) - the
// recorded pointer would be stale. A level cannot be torn down within
// 1200 ms of init in practice (the intro alone takes longer), so the
// pointer is alive when this runs.
void delayedPopupAndAdd(void *state, int baseLimit, uintptr_t setter) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1200));
    if (state != g_lastGameState.load()) return;
    if (!showOverlayPopup()) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                "Extra moves overlay failed; add still applies");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    if (state != g_lastGameState.load()) return;
    reinterpret_cast<void (*)(void *, int)>(setter)(state, baseLimit + EXTRA_MOVES);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Extra moves delayed add, amount=%d", EXTRA_MOVES);
}
#endif


int moveLimit(void *state) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    const uintptr_t base = activeBase.load();
    const GameProfile *profile = activeProfile.load();
    if (profile == nullptr) return 0;
    const int limit = reinterpret_cast<int (*)(void *)>(base + profile->moveLimitGetter)(state);
    if (caller == base + profile->trackerMoveLimitReturn && limit > 0
            && limit <= std::numeric_limits<int>::max() - EXTRA_MOVES) {
#if !CANDY_CRUSH_SODA
        // New level? The GameState pointer is the level identity.
        if (state != g_lastGameState.load()) {
            g_lastGameState.store(state);
            g_overlayShownThisLevel.store(false);
        }
        // Overlay path (once per level): return the ORIGINAL limit so the
        // counter shows base first. A detached thread shows the patch's own
        // "+105" overlay ~1200 ms later (when the board is visible) and adds
        // 105 ~1500 ms after that, just after the overlay disappears, so the
        // counter ticks after the popup. The JNI bridge must be ready at
        // this point; if it is not, fall back to the baked-in boost below
        // (bonus never lost).
        if (!g_overlayShownThisLevel.load()) {
            if (g_javaVm.load() != nullptr && g_modifiersClass.load() != nullptr
                    && g_showPopupMethod.load() != nullptr) {
                const uintptr_t setter = base + profile->moveLimitSetter;
                try {
                    std::thread(delayedPopupAndAdd, state, limit, setter).detach();
                } catch (...) {
                    // Thread spawn failed: fall through to the baked-in
                    // boost below (bonus never lost).
                    __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                            "Extra moves delayed add thread failed; using baked-in boost");
                    reinterpret_cast<void (*)(void *, int)>(setter)(state, limit + EXTRA_MOVES);
                    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Extra moves added, amount=%d", EXTRA_MOVES);
                    return limit + EXTRA_MOVES;
                }
                g_overlayShownThisLevel.store(true);
                __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
                        "Extra moves overlay scheduled, base limit=%d", limit);
                return limit;
            }
            // Bridge not ready: fall through to the baked-in boost below.
            __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                    "Extra moves overlay skipped: JNI bridge not ready; using baked-in boost");
        }
#endif
        // The tracker stores this function's return value (w0) as the move
        // limit, so the boosted value must be RETURNED as well as written
        // via the setter — returning the original limit discards the bonus.
        reinterpret_cast<void (*)(void *, int)>(base + profile->moveLimitSetter)(state, limit + EXTRA_MOVES);
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Extra moves added, amount=%d", EXTRA_MOVES);
        return limit + EXTRA_MOVES;
    }
    return limit;
}

Redirects redirects;

jint activate(jint features) {
    if (redirects.pending) return redirects.recover();
    if (features == 0 || (features & ~(UNLOCK_SLOTS | ADD_MOVES)) != 0) return -1;
    void *handle = dlopen(GAME_LIBRARY, RTLD_NOW | RTLD_NOLOAD);
    if (handle == nullptr) return 0;
    std::unique_ptr<void, decltype(&dlclose)> library(handle, &dlclose);
    void *symbol = dlsym(handle, "Java_com_king_http_HttpManager_on_1data");
    Dl_info info = {};
    struct stat file = {};
    if (symbol == nullptr || dladdr(symbol, &info) == 0 || info.dli_fbase == nullptr
            || info.dli_fname == nullptr || stat(info.dli_fname, &file) != 0) return -1;
    const GameProfile *profile = nullptr;
    for (const auto &candidate : GAME_PROFILES) {
        if (file.st_size == candidate.librarySize) profile = &candidate;
    }
    if (profile == nullptr) return -1;
    const uintptr_t base = reinterpret_cast<uintptr_t>(info.dli_fbase);
    if (!segmentsMatch(base, *profile)
            || std::memcmp(reinterpret_cast<void *>(base + BUILD_ID_OFFSET),
                    profile->buildId.data(), profile->buildIdSize) != 0) {
        return -1;
    }
    redirects = {};
    auto &changes = redirects.changes;
    auto &changeCount = redirects.changeCount;
    if ((features & UNLOCK_SLOTS) != 0) {
        for (size_t index = 0; index < profile->unlockGetterCount; index++) {
            const auto &getter = profile->unlockGetters[index];
            changes[changeCount++] = {base + getter.vtable + UNLOCK_SLOT,
                    base + getter.method, reinterpret_cast<uintptr_t>(&unlocked)};
        }
    }
    if ((features & ADD_MOVES) != 0) {
#if CANDY_CRUSH_SODA
        const auto branch = [](uintptr_t from, uintptr_t to, bool link = false) {
            const auto difference = static_cast<intptr_t>(to) - static_cast<intptr_t>(from);
            return static_cast<uint32_t>((link ? 0x94000000 : 0x14000000)
                    | ((difference / sizeof(uint32_t)) & 0x3ffffff));
        };
        const uint32_t callAdjustDisplay = branch(profile->displayMoves, profile->adjustDisplay, true);
        const std::array<uint32_t, 3> adjustDisplayCode = {
            0x31001433, 0x1a936033, branch(profile->adjustDisplay + 2 * sizeof(uint32_t), profile->finishDisplay),
        };
        constexpr std::array<uint32_t, 3> FINISH_DISPLAY_CODE = {0x7100003f, 0x1a81c273, 0xd65f03c0};
        const uint32_t branchToAdjustMoves = branch(profile->initializeMoves, profile->adjustMoves);
        const std::array<uint32_t, 4> adjustMovesCode = {
            0x31001428, 0x1a886028, 0x7100003f,
            branch(profile->adjustMoves + 3 * sizeof(uint32_t), profile->storeMoves),
        };
        const std::array<uint32_t, 3> storeMovesCode = {
            0x1a81c101, 0x29000401,
            branch(profile->storeMoves + 2 * sizeof(uint32_t), profile->initializeMoves + sizeof(uint32_t)),
        };
        if (*reinterpret_cast<uint32_t *>(base + profile->displayMoves) != callAdjustDisplay
                || std::memcmp(reinterpret_cast<void *>(base + profile->adjustDisplay),
                        adjustDisplayCode.data(), sizeof(adjustDisplayCode)) != 0
                || std::memcmp(reinterpret_cast<void *>(base + profile->finishDisplay),
                        FINISH_DISPLAY_CODE.data(), sizeof(FINISH_DISPLAY_CODE)) != 0
                || *reinterpret_cast<uint32_t *>(base + profile->initializeMoves) != branchToAdjustMoves
                || std::memcmp(reinterpret_cast<void *>(base + profile->adjustMoves),
                        adjustMovesCode.data(), sizeof(adjustMovesCode)) != 0
                || std::memcmp(reinterpret_cast<void *>(base + profile->storeMoves),
                        storeMovesCode.data(), sizeof(storeMovesCode)) != 0) return -1;
#else
        if (*reinterpret_cast<uintptr_t *>(base + profile->moveLimitSlot + sizeof(uintptr_t))
                != base + profile->moveLimitSetter) return -1;
        changes[changeCount++] = {base + profile->moveLimitSlot, base + profile->moveLimitGetter,
                reinterpret_cast<uintptr_t>(&moveLimit)};
        // Unlock All Levels (local only): CProgress vtable slot 4 is the
        // level-unlock check (bool, takes a level GUID, returns whether
        // the level's ordinal is within the unlocked range). Replacing
        // it with `unlocked` (always true) makes every level report
        // unlocked, so the map shows all levels unlocked. Located per
        // version by the GUID-validation fingerprint from the an1 1.325
        // unlock function (see preserve/LEVEL-UNLOCK-AN1.md): the
        // [guid]==0 / [guid]==2 && [guid+4]==0x312d / sign-of-[guid+0x14]
        // checks plus the ordinal comparison. CProgress slot 4 is the
        // single clear match per version (1.340 0x330a930, 1.341
        // 0x339712c, 1.342 0x3c1f504); the unlock strings themselves have
        // 0 code refs in 1.340+ (data-broker keys, telemetry removed).
        // Local-only: no King server sync; the official online account's
        // progress is unaffected.
        changes[changeCount++] = {base + profile->levelUnlockSlot,
                base + profile->levelUnlockFunction,
                reinterpret_cast<uintptr_t>(&unlocked)};
#endif
    }
    const long pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize <= 0) return -1;
    const auto pageMask = static_cast<uintptr_t>(pageSize) - 1;
    redirects.pageSize = static_cast<size_t>(pageSize);
    auto &pages = redirects.pages;
    auto &pageCount = redirects.pageCount;
    for (size_t index = 0; index < changeCount; index++) {
        auto &change = changes[index];
        const uintptr_t current = reinterpret_cast<std::atomic<uintptr_t> *>(change.slot)->load();
        if (current != change.expected && current != change.replacement) return -1;
        change.original = current;
        const uintptr_t page = change.slot & ~pageMask;
        bool found = false;
        for (size_t existing = 0; existing < pageCount; existing++) {
            if (pages[existing].address == page) found = true;
        }
        if (!found) {
            if (pageCount == pages.size()) return -1;
            const int protection = protectionAt(page, pageSize);
            if (protection < 0 || (protection & PROT_READ) == 0) return -1;
            pages[pageCount++] = {page, protection};
        }
    }
    activeBase.store(base);
    activeProfile.store(profile);
    const int result = redirects.install();
    if (result != 1) return result;
    if ((features & UNLOCK_SLOTS) != 0) {
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
                "Booster slots unlocked, count=%zu", profile->unlockGetterCount);
    }
    if ((features & ADD_MOVES) != 0) {
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Extra moves enabled, amount=%d", EXTRA_MOVES);
#if !CANDY_CRUSH_SODA
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Levels unlocked locally");
#endif
    }
    return 1;
}

}

extern "C" JNIEXPORT jint JNICALL
Java_app_hxreborn_extension_candycrushsaga_modifiers_GameModifiers_activate(JNIEnv *env, jclass, jint features) {
#if !CANDY_CRUSH_SODA
    // Save the JNI bridge for the overlay upcall (once): the JavaVM, a global
    // ref to GameModifiers, and the static showExtraMovesPopup method ID.
    // FindClass/GlobalRef must happen here, on this JNI call — from the game
    // thread the class-loader context is wrong. Retried on the next
    // activate() attempt if it fails (g_javaVm stays null).
    if (g_javaVm.load() == nullptr && env != nullptr) {
        JavaVM *vm = nullptr;
        if (env->GetJavaVM(&vm) == JNI_OK && vm != nullptr) {
            jclass local = env->FindClass("app/hxreborn/extension/candycrushsaga/modifiers/GameModifiers");
            if (local != nullptr) {
                jobject global = env->NewGlobalRef(local);
                env->DeleteLocalRef(local);
                jmethodID method = nullptr;
                if (global != nullptr) {
                    method = env->GetStaticMethodID(
                            reinterpret_cast<jclass>(global), "showExtraMovesPopup", "(I)V");
                }
                if (global != nullptr && method != nullptr) {
                    g_modifiersClass.store(reinterpret_cast<jclass>(global));
                    g_showPopupMethod.store(method);
                    g_javaVm.store(vm);
                } else if (global != nullptr) {
                    env->DeleteGlobalRef(global);
                }
            }
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
    }
#endif
    return activate(features);
}
