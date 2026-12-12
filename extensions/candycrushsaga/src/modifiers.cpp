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
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>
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
    // Diagnostic hooks (Saga only; 0 for Soda): LOG-ONLY observer
    // wrappers. Each calls the original, logs the result, and returns
    // the original's return value UNCHANGED (except the unlock slot,
    // which keeps the v1.4.0 forced-true behaviour and logs the original
    // return alongside it). Installed in the ADD_MOVES branch alongside
    // the v1.4.0 hooks; a slot mismatch SKIPS that hook with a warning
    // and never fails activate(). Addresses measured per version (see
    // preserve/LEVEL-UNLOCK.md, preserve/BOOSTER-PARALLEL.md):
    //   diagLevelIntSlot/Fn    CLevelProgression vtable slot 3
    //                          (per-level int; calls GetLevelState)
    //   diagLevelStateSlot/Fn  CLevelProgression vtable slot 5
    //                          (GetLevelState; 0x38-byte state + has_value)
    //   diagBoosterClickSlot/Fn  CInGameBoosterMenu listener vtable slot 2
    //                          (the booster click handler)
    //   diagBoosterCanUseSlot/Fn CBoosterSystem vtable slot 3 (can-use)
    //   diagBoosterGuardSlot/Fn  CInGameInteractionGuard vtable slot 3
    //                          (the busy-guard check)
    //   diagBoosterActivateSlot/Fn CInGameBoosterManager vtable slot 37
    //                          (activation; sets [manager+0x120])
    uintptr_t diagLevelIntSlot;
    uintptr_t diagLevelIntFn;
    uintptr_t diagLevelStateSlot;
    uintptr_t diagLevelStateFn;
    uintptr_t diagBoosterClickSlot;
    uintptr_t diagBoosterClickFn;
    uintptr_t diagBoosterCanUseSlot;
    uintptr_t diagBoosterCanUseFn;
    uintptr_t diagBoosterGuardSlot;
    uintptr_t diagBoosterGuardFn;
    uintptr_t diagBoosterActivateSlot;
    uintptr_t diagBoosterActivateFn;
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
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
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
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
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
        0x4e3a448, 0x3302a14, 0x4e3a458, 0x330374c,
        0x4e7eee8, 0x36d672c, 0x4e83b50, 0x3726bc4,
        0x4c96ee8, 0x1da1914, 0x4e31db0, 0x328671c,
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
        0x4f96450, 0x338f210, 0x4f96460, 0x338ff48,
        0x4fdb150, 0x37657d0, 0x4fdfba0, 0x37b6558,
        0x4df3080, 0x1e40390, 0x4f8dd98, 0x3312eec,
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
        0x58b54a8, 0x3c17fc0, 0x58b54b8, 0x3c18cf8,
        0x58fa228, 0x3feed04, 0x58fec78, 0x403faec,
        0x56db430, 0x21419d8, 0x58acc20, 0x3b9b0a0,
    },
}};
#endif

std::atomic<const GameProfile *> activeProfile{nullptr};

bool unlocked(const void *, const void *) {
    return true;
}

#if !CANDY_CRUSH_SODA
// ---------------------------------------------------------------------------
// DIAGNOSTIC build (v1.4.2): LOG-ONLY hooks for the two blocked features
// (Unlock All Levels + parallel boosters). NO behaviour change: every
// wrapper calls the original, logs the result, and returns the original's
// return value UNCHANGED — except diagUnlock, which preserves the v1.4.0
// forced-true behaviour and logs the original return alongside it. The
// log goes to logcat (tag hxCandyCrush) AND to a file on the phone (the
// primary delivery channel — the user sends it with a file manager, no
// ADB/logcat needed). v1.4.1 wrote the file to the game's own folder
// (/sdcard/Android/data/com.king.candycrushsaga/files/hxCandyCrush.log),
// which the user cannot open on Android 11+ (scoped storage). v1.4.2
// writes it to Downloads/hxCandyCrush.log instead, via MediaStore from
// the Java side (GameModifiers.appendDiagLog): the game declares NO
// storage permission and targets API 37, so a plain fopen() of Downloads
// from native code would fail with EACCES — MediaStore needs no
// permission for the app's own files (API 29+). The Java side buffers
// lines (50,000-line cap) and rewrites the file at most once per
// 500 ms. If Downloads is unavailable (no Activity, MediaStore failure),
// each line falls back to the v1.4.1 app-files path (append mode,
// flushed after every write); if that cannot be opened either, logging
// falls back to logcat only (and says so once). Which destination is in
// use is logged once to logcat.
// ---------------------------------------------------------------------------
constexpr char DIAG_LOG_PATH[] = "/sdcard/Android/data/com.king.candycrushsaga/files/hxCandyCrush.log";
constexpr int DIAG_LOG_MAX_LINES = 50000;
std::mutex g_diagMutex;
std::atomic<FILE *> g_diagFile{nullptr};
std::atomic<bool> g_diagFileFailed{false};
std::atomic<int> g_diagLineCount{0};
std::atomic<uint64_t> g_diagStartMs{0};
// Diagnostic log destination: 0 = not announced yet, 1 = Downloads
// (MediaStore), 2 = app files (fallback). Announced once to logcat.
std::atomic<int> g_diagDest{0};

uint64_t diagNowMs() {
    timespec ts = {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000 + static_cast<uint64_t>(ts.tv_nsec) / 1000000;
}

// Sends one diagnostic line to the Java side (defined below, after the
// JNI bridge globals); returns true when Java accepted the line for
// Downloads, false when Downloads is unavailable (fallback to the
// app-files log).
bool diagLogToJava(const char *line);

void diagLog(const char *format, ...) {
    char message[512];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "DIAG %s", message);
    const int lineCount = g_diagLineCount.fetch_add(1);
    if (lineCount >= DIAG_LOG_MAX_LINES) {
        if (lineCount == DIAG_LOG_MAX_LINES) {
            __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                    "DIAG log file line cap reached (%d); file logging stopped", DIAG_LOG_MAX_LINES);
        }
        return;
    }
    // Relative timestamp (session start = first diagLog call). The
    // timestamped line is built once and sent to BOTH destinations, so
    // the Downloads copy and the fallback copy carry identical lines.
    uint64_t startMs = g_diagStartMs.load();
    if (startMs == 0) {
        const uint64_t now = diagNowMs();
        if (!g_diagStartMs.compare_exchange_strong(startMs, now)) {
            startMs = g_diagStartMs.load();
        } else {
            startMs = now;
        }
    }
    const uint64_t nowMs = diagNowMs();
    const uint64_t relMs = nowMs >= startMs ? nowMs - startMs : 0;
    char line[600];
    std::snprintf(line, sizeof(line), "[+%llu ms] %s",
            static_cast<unsigned long long>(relMs), message);
    // v1.4.2: Downloads first (Java/MediaStore); app files as fallback.
    // Which destination is in use is announced once to logcat.
    if (diagLogToJava(line)) {
        int expected = 0;
        if (g_diagDest.compare_exchange_strong(expected, 1)) {
            __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
                    "Diag log: Downloads (MediaStore) hxCandyCrush.log");
        }
        return;
    }
    {
        int expected = 0;
        if (g_diagDest.compare_exchange_strong(expected, 2)) {
            __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                    "Diag log: Downloads unavailable; using app files (fallback) %s", DIAG_LOG_PATH);
        }
    }
    if (g_diagFileFailed.load()) return;
    std::lock_guard<std::mutex> lock(g_diagMutex);
    FILE *file = g_diagFile.load();
    if (file == nullptr) {
        file = std::fopen(DIAG_LOG_PATH, "a");
        if (file == nullptr) {
            // The game's external files dir may not exist yet; create it.
            mkdir("/sdcard/Android", 0777);
            mkdir("/sdcard/Android/data", 0777);
            mkdir("/sdcard/Android/data/com.king.candycrushsaga", 0777);
            mkdir("/sdcard/Android/data/com.king.candycrushsaga/files", 0777);
            file = std::fopen(DIAG_LOG_PATH, "a");
        }
        if (file == nullptr) {
            g_diagFileFailed.store(true);
            __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                    "DIAG log file unavailable (%s); logcat only", DIAG_LOG_PATH);
            return;
        }
        g_diagFile.store(file);
        std::fprintf(file, "=== hxCandyCrush diagnostic log ===\n");
        std::fprintf(file, "=== file: %s ===\n", DIAG_LOG_PATH);
        std::fprintf(file, "=== tag: hxCandyCrush (logcat) ===\n");
        std::fflush(file);
    }
    std::fprintf(file, "%s\n", line);
    std::fflush(file);
}

// Originals for the diagnostic wrappers (saved in activate() before the
// slots are replaced; the wrappers call through these).
std::atomic<uintptr_t> g_origUnlock{0};
std::atomic<uintptr_t> g_origLevelInt{0};
std::atomic<uintptr_t> g_origLevelState{0};
std::atomic<uintptr_t> g_origBoosterClick{0};
std::atomic<uintptr_t> g_origBoosterCanUse{0};
std::atomic<uintptr_t> g_origBoosterGuard{0};
std::atomic<uintptr_t> g_origBoosterActivate{0};

// CProgress vtable slot 4 (the unlock check): preserves the v1.4.0
// behaviour (always true) and logs the original return + the GUID
// fields so calls for the same level can be correlated. GUID layout
// (from the fingerprint): [0]=u32, [4]=u16 (0x312d), [0x14]=i32.
bool diagUnlock(const void *thiz, const void *guid) {
    using UnlockFn = bool (*)(const void *, const void *);
    const auto orig = reinterpret_cast<UnlockFn>(g_origUnlock.load());
    const bool originalReturn = orig != nullptr ? orig(thiz, guid) : false;
    uint32_t guid0 = 0;
    uint16_t guid4 = 0;
    int32_t guid14 = 0;
    if (guid != nullptr) {
        const auto *bytes = reinterpret_cast<const uint8_t *>(guid);
        std::memcpy(&guid0, bytes, sizeof(guid0));
        std::memcpy(&guid4, bytes + 4, sizeof(guid4));
        std::memcpy(&guid14, bytes + 0x14, sizeof(guid14));
    }
    diagLog("UNLOCK thiz=%p guid0=%u guid4=0x%x guid14=%d orig=%d forced=1 caller=%p",
            thiz, guid0, guid4, guid14, originalReturn ? 1 : 0,
            __builtin_return_address(0));
    return true;
}

// CLevelProgression vtable slot 3 (per-level int; calls GetLevelState
// and returns the int at state+0x30, or 0 when there is no state entry).
// The level id is at [key+0x14].
int diagLevelInt(void *thiz, const void *key) {
    using LevelIntFn = int (*)(void *, const void *);
    const auto orig = reinterpret_cast<LevelIntFn>(g_origLevelInt.load());
    const int result = orig != nullptr ? orig(thiz, key) : 0;
    int32_t levelId = -1;
    if (key != nullptr) {
        std::memcpy(&levelId, reinterpret_cast<const uint8_t *>(key) + 0x14, sizeof(levelId));
    }
    diagLog("LEVELINT thiz=%p level=%d result=%d caller=%p",
            thiz, levelId, result, __builtin_return_address(0));
    return result;
}

// CLevelProgression vtable slot 5 (GetLevelState): returns a 0x38-byte
// state + 1 has_value byte (0x39 bytes) BY VALUE via the x8 indirect-
// result register. The wrapper is declared with the same struct-return
// type so the compiler passes x8 through to the original and back to
// the caller unchanged. has_value is at result+0x38; the int is at
// result+0x30.
struct LevelStateResult {
    alignas(16) std::array<uint8_t, 0x40> bytes;
};
using GetLevelStateFn = LevelStateResult (*)(void *, const void *);
LevelStateResult diagGetLevelState(void *thiz, const void *key) {
    const auto orig = reinterpret_cast<GetLevelStateFn>(g_origLevelState.load());
    LevelStateResult result = {};
    if (orig != nullptr) result = orig(thiz, key);
    int32_t levelId = -1;
    if (key != nullptr) {
        std::memcpy(&levelId, reinterpret_cast<const uint8_t *>(key) + 0x14, sizeof(levelId));
    }
    const int hasValue = result.bytes[0x38] != 0 ? 1 : 0;
    int32_t stateInt = 0;
    std::memcpy(&stateInt, result.bytes.data() + 0x30, sizeof(stateInt));
    diagLog("LEVELSTATE thiz=%p level=%d has_value=%d state_int=%d caller=%p",
            thiz, levelId, hasValue, stateInt, __builtin_return_address(0));
    return result;
}

// CInGameBoosterMenu listener vtable slot 2 (the booster click
// handler). void; the booster identity comes from the can-use /
// activation logs that follow it.
void diagBoosterClick(void *thiz, void *a1, void *a2) {
    using ClickFn = void (*)(void *, void *, void *);
    const auto orig = reinterpret_cast<ClickFn>(g_origBoosterClick.load());
    if (orig != nullptr) orig(thiz, a1, a2);
    diagLog("BOOSTER click fired thiz=%p caller=%p", thiz, __builtin_return_address(0));
}

// CBoosterSystem vtable slot 3 (can-use): (this, booster enum) -> bool.
bool diagBoosterCanUse(void *thiz, int booster) {
    using CanUseFn = bool (*)(void *, int);
    const auto orig = reinterpret_cast<CanUseFn>(g_origBoosterCanUse.load());
    const bool result = orig != nullptr ? orig(thiz, booster) : false;
    diagLog("BOOSTER canuse booster=%d result=%d thiz=%p caller=%p",
            booster, result ? 1 : 0, thiz, __builtin_return_address(0));
    return result;
}

// CInGameInteractionGuard vtable slot 3 (the busy-guard check):
// (this, id) -> bool.
bool diagBoosterGuard(void *thiz, int id) {
    using GuardFn = bool (*)(void *, int);
    const auto orig = reinterpret_cast<GuardFn>(g_origBoosterGuard.load());
    const bool result = orig != nullptr ? orig(thiz, id) : false;
    diagLog("BOOSTER guard id=%d result=%d thiz=%p caller=%p",
            id, result ? 1 : 0, thiz, __builtin_return_address(0));
    return result;
}

// CInGameBoosterManager vtable slot 37 (activation): (this, a1, a2,
// booster, a4) -> void. The booster is x3 (stored as 8 bytes to
// [manager+0x120]); the active booster is read back from [manager+0x120]
// after the original runs.
void diagBoosterActivate(void *thiz, void *a1, void *a2, void *booster, int a4) {
    using ActivateFn = void (*)(void *, void *, void *, void *, int);
    const auto orig = reinterpret_cast<ActivateFn>(g_origBoosterActivate.load());
    if (orig != nullptr) orig(thiz, a1, a2, booster, a4);
    void *active = nullptr;
    if (thiz != nullptr) {
        active = *reinterpret_cast<void * const *>(reinterpret_cast<const uint8_t *>(thiz) + 0x120);
    }
    diagLog("BOOSTER activate booster=%p active120=%p thiz=%p caller=%p",
            booster, active, thiz, __builtin_return_address(0));
}

// Adds one diagnostic (log-only) hook to the changes array. Validates
// that the slot holds the expected function; on mismatch the hook is
// SKIPPED with a warning and activate() continues (never fails the
// patch — a wrong diagnostic address must not break the v1.4.0
// behaviour). On success the original is saved for the wrapper.
bool addDiagHook(Change *changes, size_t &changeCount, size_t maxChanges,
        uintptr_t base, uintptr_t slot, uintptr_t expectedFn,
        uintptr_t wrapperFn, std::atomic<uintptr_t> &origStorage, const char *name) {
    if (slot == 0 || expectedFn == 0) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                "Diagnostic hook skipped: %s not available for this version", name);
        return false;
    }
    const uintptr_t current = reinterpret_cast<std::atomic<uintptr_t> *>(base + slot)->load();
    if (current != base + expectedFn && current != wrapperFn) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                "Diagnostic hook skipped: %s slot mismatch (current=%p expected=%p)",
                name, reinterpret_cast<void *>(current),
                reinterpret_cast<void *>(base + expectedFn));
        return false;
    }
    if (current == base + expectedFn) origStorage.store(base + expectedFn);
    if (origStorage.load() == 0) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                "Diagnostic hook skipped: %s original unknown", name);
        return false;
    }
    if (changeCount >= maxChanges) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                "Diagnostic hook skipped: %s no free change slot", name);
        return false;
    }
    changes[changeCount++] = {base + slot, base + expectedFn, wrapperFn};
    return true;
}
#endif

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
// v1.4.2: GameModifiers.appendDiagLog(String)Z — the Downloads log
// upcall. Looked up in the JNI activate() wrapper alongside
// showExtraMovesPopup; null when the Java method is absent (then the
// diagnostic log uses the app-files fallback only).
std::atomic<jmethodID> g_appendDiagLogMethod{nullptr};
// Overlay state: the GameState pointer is the level identity.
std::atomic<void *> g_lastGameState{nullptr};
std::atomic<bool> g_overlayShownThisLevel{false};

// Sends one diagnostic line to the Java side (GameModifiers.appendDiagLog),
// which writes it to Downloads/hxCandyCrush.log via MediaStore. Returns
// true when Java accepted the line (buffered and/or flushed to
// Downloads); false when the bridge is not ready or Java reports
// Downloads unavailable — the caller then falls back to the app-files
// log. Uses the same attach pattern as showOverlayPopup.
bool diagLogToJava(const char *line) {
    JavaVM *vm = g_javaVm.load();
    jclass clazz = g_modifiersClass.load();
    jmethodID method = g_appendDiagLogMethod.load();
    if (vm == nullptr || clazz == nullptr || method == nullptr) return false;
    JNIEnv *env = nullptr;
    const jint getEnvResult = vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6);
    bool attachedHere = false;
    if (getEnvResult == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK || env == nullptr) return false;
        attachedHere = true;
    } else if (getEnvResult != JNI_OK) {
        return false;
    }
    jstring text = env->NewStringUTF(line);
    bool ok = false;
    if (text != nullptr) {
        ok = env->CallStaticBooleanMethod(clazz, method, text) == JNI_TRUE;
        env->DeleteLocalRef(text);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        ok = false;
    }
    if (attachedHere) vm->DetachCurrentThread();
    return ok;
}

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
        // DIAGNOSTIC (v1.4.1): the unlock slot now points at diagUnlock,
        // which calls the original, logs its return + the forced return
        // (true), and returns true — preserving the v1.4.0 behaviour
        // exactly. The original is the expected function (validated by
        // the loop below before install).
        g_origUnlock.store(base + profile->levelUnlockFunction);
        changes[changeCount++] = {base + profile->levelUnlockSlot,
                base + profile->levelUnlockFunction,
                reinterpret_cast<uintptr_t>(&diagUnlock)};
        // DIAGNOSTIC observer hooks (log-only). Each is added only if
        // its slot holds the expected function; a mismatch SKIPS that
        // hook with a warning and never fails activate().
        const bool diagLevelIntOk = addDiagHook(changes.data(), changeCount, changes.size(),
                base, profile->diagLevelIntSlot, profile->diagLevelIntFn,
                reinterpret_cast<uintptr_t>(&diagLevelInt), g_origLevelInt, "LevelInt");
        const bool diagLevelStateOk = addDiagHook(changes.data(), changeCount, changes.size(),
                base, profile->diagLevelStateSlot, profile->diagLevelStateFn,
                reinterpret_cast<uintptr_t>(&diagGetLevelState), g_origLevelState, "LevelState");
        const bool diagClickOk = addDiagHook(changes.data(), changeCount, changes.size(),
                base, profile->diagBoosterClickSlot, profile->diagBoosterClickFn,
                reinterpret_cast<uintptr_t>(&diagBoosterClick), g_origBoosterClick, "BoosterClick");
        const bool diagCanUseOk = addDiagHook(changes.data(), changeCount, changes.size(),
                base, profile->diagBoosterCanUseSlot, profile->diagBoosterCanUseFn,
                reinterpret_cast<uintptr_t>(&diagBoosterCanUse), g_origBoosterCanUse, "BoosterCanUse");
        const bool diagGuardOk = addDiagHook(changes.data(), changeCount, changes.size(),
                base, profile->diagBoosterGuardSlot, profile->diagBoosterGuardFn,
                reinterpret_cast<uintptr_t>(&diagBoosterGuard), g_origBoosterGuard, "BoosterGuard");
        const bool diagActivateOk = addDiagHook(changes.data(), changeCount, changes.size(),
                base, profile->diagBoosterActivateSlot, profile->diagBoosterActivateFn,
                reinterpret_cast<uintptr_t>(&diagBoosterActivate), g_origBoosterActivate, "BoosterActivate");
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
                "Diagnostic hooks: LevelInt=%d LevelState=%d Click=%d CanUse=%d Guard=%d Activate=%d",
                diagLevelIntOk ? 1 : 0, diagLevelStateOk ? 1 : 0, diagClickOk ? 1 : 0,
                diagCanUseOk ? 1 : 0, diagGuardOk ? 1 : 0, diagActivateOk ? 1 : 0);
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
        // DIAGNOSTIC (v1.4.2): create the log file now (header on first
        // open) and record the session start, so the file exists even if
        // the user only opens the map and taps a level. The log goes to
        // Downloads/hxCandyCrush.log (MediaStore); if Downloads is
        // unavailable it falls back to the app's own files dir.
        diagLog("DIAGNOSTIC session start; log file Downloads/hxCandyCrush.log (MediaStore), fallback %s", DIAG_LOG_PATH);
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
                "Diagnostic logging enabled; Downloads/hxCandyCrush.log (MediaStore), fallback %s", DIAG_LOG_PATH);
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
    // activate() attempt if it fails (g_javaVm stays null). v1.4.2 also
    // looks up appendDiagLog (the Downloads log upcall); it is stored
    // independently, so a missing diag method never breaks the popup.
    if (g_javaVm.load() == nullptr && env != nullptr) {
        JavaVM *vm = nullptr;
        if (env->GetJavaVM(&vm) == JNI_OK && vm != nullptr) {
            jclass local = env->FindClass("app/hxreborn/extension/candycrushsaga/modifiers/GameModifiers");
            if (local != nullptr) {
                jobject global = env->NewGlobalRef(local);
                env->DeleteLocalRef(local);
                jmethodID popupMethod = nullptr;
                jmethodID diagMethod = nullptr;
                if (global != nullptr) {
                    popupMethod = env->GetStaticMethodID(
                            reinterpret_cast<jclass>(global), "showExtraMovesPopup", "(I)V");
                    if (env->ExceptionCheck()) env->ExceptionClear();
                    diagMethod = env->GetStaticMethodID(
                            reinterpret_cast<jclass>(global), "appendDiagLog", "(Ljava/lang/String;)Z");
                    if (env->ExceptionCheck()) env->ExceptionClear();
                }
                if (global != nullptr && (popupMethod != nullptr || diagMethod != nullptr)) {
                    g_modifiersClass.store(reinterpret_cast<jclass>(global));
                    if (popupMethod != nullptr) g_showPopupMethod.store(popupMethod);
                    if (diagMethod != nullptr) g_appendDiagLogMethod.store(diagMethod);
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
