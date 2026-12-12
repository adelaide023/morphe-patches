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
#include <cstdint>
#include <cstring>
#include <memory>
#include <limits>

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
    // "+105" popup (Saga only; 0 for Soda): the game's own
    // CIngameExtraMovesAnimator::PlayAnimation(int) renders the "+N" popup.
    // See preserve/POPUP-PHASE2.md. All addresses measured from the game
    // binaries; the 1.340/1.342 service-vtable values were re-verified
    // (0x4e850d8 / 0x5900200).
    uintptr_t playAnimation;
    uintptr_t extraMovesSetupSlot;
    uintptr_t extraMovesSetup;
    uintptr_t hudLoadSlot;
    uintptr_t hudLoad;
    uintptr_t extraMovesServiceVtable;
    // Grant flow (Saga only; 0 for Soda): drive the game's own grant —
    // PlayAnimation(animator, 105) + fabricated [service+storedOffset] +
    // ApplyMoves(service). See preserve/POPUP-GRANTFLOW.md. All addresses
    // measured from the game binaries.
    uintptr_t applyMoves;
    uintptr_t extraMovesObserverSlot;
    uintptr_t extraMovesObserver;
    uintptr_t storedMovesDataOffset;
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
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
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
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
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
        0x3737a6c, 0x4e85110, 0x3736924, 0x4e80dd8, 0x36ecd30, 0x4e850d8,
        0x3736450, 0x4e85100, 0x3736110, 0x128,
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
        0x37c74d4, 0x4fe1160, 0x37c638c, 0x4fdd040, 0x377d30c, 0x4fe1128,
        0x37c5eb8, 0x4fe1150, 0x37c5b78, 0x128,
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
        0x4050b68, 0x5900238, 0x404f5b4, 0x58fc118, 0x4006838, 0x5900200,
        0x404f0e0, 0x5900228, 0x404edc4, 0x140,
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
// "+105" grant flow (game-style, Saga only): the game's own grant —
// PlayAnimation(animator, 105) shows the "+105" popup, then ApplyMoves()
// adds 105 to the counter (base -> popup -> base+105), exactly like the
// game's own +1 popup adds to the current moves. The service is captured
// by hooking the CIngameExtraMoves setup method and, primarily, the
// observer (vtable[5]) — the observer fires on the first real grant, and
// its `this` IS the service. The grant fires from CGameHud::Load (after
// the original Load returns). moveLimit returns the ORIGINAL limit when
// the grant path is available, else limit+105 as fallback so the bonus
// is never lost. See preserve/POPUP-GRANTFLOW.md. All addresses measured
// from the game binaries.
std::atomic<void *> g_extraMovesService{nullptr};
// Grant-flow state: the GameState pointer is the level identity.
std::atomic<void *> g_lastGameState{nullptr};
std::atomic<bool> g_grantedThisLevel{false};
std::atomic<bool> g_grantPending{false};
// Originals, taken from the profile's expected addresses (not slot reads)
// so a re-activation can never recurse into the hooks below.
std::atomic<uintptr_t> g_origSetup{0};
std::atomic<uintptr_t> g_origHudLoad{0};
std::atomic<uintptr_t> g_origObserver{0};
// Fabricated moves-data (0x30 bytes) for the grant: a copy of a real config
// element with amount -> 105 and both publish flags -> 1. Lives in our .so
// memory; [service+storedOffset] points at it only during ApplyMoves.
alignas(8) uint8_t g_fabricated[0x30];

bool animatorLoaded(void *animator) {
    if (animator == nullptr) return false;
    // [animator+0x48] loaded flag, [animator+0x30] HUD node (POPUP-PHASE2.md §3).
    return *reinterpret_cast<uint8_t *>(reinterpret_cast<char *>(animator) + 0x48) != 0
            && *reinterpret_cast<void **>(reinterpret_cast<char *>(animator) + 0x30) != nullptr;
}

// Scan the moves-data vector ([service+0x108, +0x110)) for the config
// element whose scene XML is the resting-bonus one (first choice) or the
// crash-compensation one (fallback; 1.342 has no resting-bonus element),
// and return its animator from [element+0x18]. Returns true only if the
// animator is loaded — the grant path is available only then. The element
// pointer is needed to build the fabricated moves-data for ApplyMoves.
bool findGrantElement(void *service, void **elementOut, void **animatorOut) {
    if (service == nullptr) return false;
    const uintptr_t base = activeBase.load();
    const GameProfile *profile = activeProfile.load();
    if (base == 0 || profile == nullptr) return false;
    // Verify it really is a CIngameExtraMoves (vtable check).
    if (*reinterpret_cast<uintptr_t *>(service) != base + profile->extraMovesServiceVtable) return false;
    const uintptr_t begin = *reinterpret_cast<uintptr_t *>(reinterpret_cast<char *>(service) + 0x108);
    const uintptr_t end = *reinterpret_cast<uintptr_t *>(reinterpret_cast<char *>(service) + 0x110);
    for (uintptr_t element = begin; element + 0x30 <= end; element += 0x30) {
        const char *path = *reinterpret_cast<const char **>(element + 0x20);
        if (path == nullptr) continue;
        if (std::strstr(path, "ingame_extra_moves_for_resting_bonus.xml") != nullptr
                || std::strstr(path, "ingame_extra_moves_for_crash_compensation.xml") != nullptr) {
            void *animator = *reinterpret_cast<void **>(element + 0x18);
            if (animator != nullptr && animatorLoaded(animator)) {
                *elementOut = reinterpret_cast<void *>(element);
                *animatorOut = animator;
                return true;
            }
        }
    }
    return false;
}

// Fires the game's own grant at HUD-Load time: PlayAnimation(animator, 105)
// shows the +105 popup, then ApplyMoves adds 105 to the counter
// (base -> popup -> base+105). Preconditions are re-verified here; on any
// precondition failure nothing happens (moveLimit already returned limit+105
// in that case, so the bonus is safe). Once the preconditions pass, the
// grant is committed: granted is marked BEFORE ApplyMoves so a re-entrant
// HUD-Load cannot double-grant, and ApplyMoves runs even if the popup
// itself returns false (the bonus must never be lost over a cosmetic
// popup failure).
bool fireGrant() {
    const uintptr_t base = activeBase.load();
    const GameProfile *profile = activeProfile.load();
    if (base == 0 || profile == nullptr) return false;
    void *service = g_extraMovesService.load();
    if (service == nullptr) return false;
    void *element = nullptr;
    void *animator = nullptr;
    if (!findGrantElement(service, &element, &animator)) return false;
    // GameState must be available BEFORE the popup: if ApplyMoves cannot
    // add, the popup must not show either.
    void *provider = *reinterpret_cast<void **>(reinterpret_cast<char *>(service) + 0x30);
    if (provider == nullptr) return false;
    const uintptr_t providerVtable = *reinterpret_cast<uintptr_t *>(provider);
    void *gameState = reinterpret_cast<void *(*)(void *)>(
            *reinterpret_cast<uintptr_t *>(providerVtable + 0x28))(provider);
    if (gameState == nullptr) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Extra moves grant skipped: GameState null");
        return false;
    }
    const bool popupOk = reinterpret_cast<bool (*)(void *, int)>(base + profile->playAnimation)(animator, EXTRA_MOVES);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Extra moves popup shown=%d", popupOk ? 1 : 0);
    if (!popupOk) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                "Extra moves popup failed; applying grant without popup");
    }
    // Commit before ApplyMoves so a re-entrant call cannot double-grant.
    g_grantedThisLevel.store(true);
    g_grantPending.store(false);
    // Fabricated moves-data: copy the real config element, change only
    // amount -> 105 and both publish flags -> 1. The data-object pointer
    // (+0x00) stays the real one (ApplyMoves calls its slot 5). Both flags
    // must be 1: if both are 0 ApplyMoves publishes nothing and the counter
    // does not move (POPUP-GRANTFLOW.md §6.2).
    std::memcpy(g_fabricated, element, 0x30);
    *reinterpret_cast<int32_t *>(g_fabricated + 0x28) = EXTRA_MOVES;
    g_fabricated[0x2c] = 1;
    g_fabricated[0x2d] = 1;
    uintptr_t *storedSlot = reinterpret_cast<uintptr_t *>(
            reinterpret_cast<char *>(service) + profile->storedMovesDataOffset);
    const uintptr_t saved = *storedSlot;
    *storedSlot = reinterpret_cast<uintptr_t>(g_fabricated);
    reinterpret_cast<void (*)(void *)>(base + profile->applyMoves)(service);
    *storedSlot = saved;
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Extra moves grant applied, amount=%d", EXTRA_MOVES);
    return true;
}

int extraMovesObserverHook(void *service, int w1, void *a2, void *a3, void *a4, void *a5, void *a6, void *a7) {
    // The observer fires on the first real grant (the +1 popup the user
    // already sees mid-level); its `this` IS the service. Capture it so the
    // grant flow works from the next level on. The setup hook alone misses
    // (Setup runs before activate()); the observer is the primary capture.
    // (The observer reads x0 (this), w1 and x2; the remaining args are
    // forwarded untouched.)
    if (service != nullptr) {
        void *previous = g_extraMovesService.load();
        if (previous != service) {
            g_extraMovesService.store(service);
            __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
                    "ExtraMoves service captured (observer)");
        }
    }
    return reinterpret_cast<int (*)(void *, int, void *, void *, void *, void *, void *, void *)>(
            g_origObserver.load())(service, w1, a2, a3, a4, a5, a6, a7);
}

void extraMovesSetupHook(void *service, void *config) {
    // Call the original setup first so the animators are created + loaded.
    reinterpret_cast<void (*)(void *, void *)>(g_origSetup.load())(service, config);
    g_extraMovesService.store(service);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "ExtraMoves service captured");
}

void hudLoadHook(void *hud) {
    reinterpret_cast<void (*)(void *)>(g_origHudLoad.load())(hud);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "GameHud Load fired, grantPending=%d granted=%d",
            g_grantPending.load() ? 1 : 0, g_grantedThisLevel.load() ? 1 : 0);
    if (!g_grantPending.load() || g_grantedThisLevel.load()) return;
    fireGrant();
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
            g_grantedThisLevel.store(false);
            g_grantPending.store(false);
        }
        // Grant path available: return the ORIGINAL limit — the grant adds
        // 105 at HUD-Load (base -> popup -> base+105). Otherwise fall back
        // to the baked-in boost so the bonus is never lost (first level
        // after a fresh patch, before any real grant captures the service).
        if (!g_grantedThisLevel.load()) {
            void *element = nullptr;
            void *animator = nullptr;
            if (findGrantElement(g_extraMovesService.load(), &element, &animator)) {
                g_grantPending.store(true);
                __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
                        "Extra moves grant pending, base limit=%d", limit);
                return limit;
            }
        }
        g_grantPending.store(false);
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
        // Grant-flow hooks (setup capture, observer capture, HUD-Load grant
        // site): verify the slots first; on mismatch skip them with a
        // warning — never fail the activation for the grant. moveLimit's
        // baked-in fallback keeps the bonus working without them.
        const uintptr_t setupCurrent = *reinterpret_cast<uintptr_t *>(base + profile->extraMovesSetupSlot);
        const uintptr_t hudCurrent = *reinterpret_cast<uintptr_t *>(base + profile->hudLoadSlot);
        const uintptr_t observerCurrent = *reinterpret_cast<uintptr_t *>(base + profile->extraMovesObserverSlot);
        if ((setupCurrent == base + profile->extraMovesSetup
                    || setupCurrent == reinterpret_cast<uintptr_t>(&extraMovesSetupHook))
                && (hudCurrent == base + profile->hudLoad
                    || hudCurrent == reinterpret_cast<uintptr_t>(&hudLoadHook))
                && (observerCurrent == base + profile->extraMovesObserver
                    || observerCurrent == reinterpret_cast<uintptr_t>(&extraMovesObserverHook))) {
            g_origSetup.store(base + profile->extraMovesSetup);
            g_origHudLoad.store(base + profile->hudLoad);
            g_origObserver.store(base + profile->extraMovesObserver);
            changes[changeCount++] = {base + profile->extraMovesSetupSlot, base + profile->extraMovesSetup,
                    reinterpret_cast<uintptr_t>(&extraMovesSetupHook)};
            changes[changeCount++] = {base + profile->hudLoadSlot, base + profile->hudLoad,
                    reinterpret_cast<uintptr_t>(&hudLoadHook)};
            changes[changeCount++] = {base + profile->extraMovesObserverSlot, base + profile->extraMovesObserver,
                    reinterpret_cast<uintptr_t>(&extraMovesObserverHook)};
        } else {
            __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                    "Extra moves grant hooks skipped: slot mismatch");
        }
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
    }
    return 1;
}

}

extern "C" JNIEXPORT jint JNICALL
Java_app_hxreborn_extension_candycrushsaga_modifiers_GameModifiers_activate(JNIEnv *, jclass, jint features) {
    return activate(features);
}
