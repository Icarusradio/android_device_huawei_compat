/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <array>
#include <atomic>
#include <climits>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>

#include <log/log.h>
#include <telephony/ril.h>

namespace radio {
namespace {

using SignalHandler = int (*)(int, int, int, RIL_Errno, void*, size_t);

constexpr char kRilSoname[] = "libril.so";
constexpr char kPrivateSignalSymbol[] =
        "_ZN5radio27currentHwSignalStrength_1_1Eiii9RIL_ErrnoPvm";
constexpr char kStandardSignalSymbol[] =
        "_ZN5radio24currentSignalStrengthIndEiii9RIL_ErrnoPvm";
constexpr int kResponseUnsolicited = 1;

struct OriginalHandlers {
    SignalHandler privateSignal = nullptr;
    SignalHandler standardIndication = nullptr;
};

OriginalHandlers ResolveOriginalHandlers() {
    OriginalHandlers handlers;
    void* libril = dlopen(kRilSoname, RTLD_NOLOAD | RTLD_NOW);
    if (libril == nullptr) {
        const char* error = dlerror();
        ALOGE("CMR signal bridge cannot resolve loaded %s: %s", kRilSoname,
              error == nullptr ? "unknown dynamic linker error" : error);
        return handlers;
    }
    dlerror();
    handlers.privateSignal = reinterpret_cast<SignalHandler>(
            dlsym(libril, kPrivateSignalSymbol));
    const char* privateError = dlerror();
    if (handlers.privateSignal == nullptr || privateError != nullptr) {
        handlers.privateSignal = nullptr;
        ALOGE("CMR signal bridge cannot resolve libril's original %s: %s",
              kPrivateSignalSymbol,
              privateError == nullptr ? "symbol not found" : privateError);
    }

    dlerror();
    handlers.standardIndication = reinterpret_cast<SignalHandler>(
            dlsym(libril, kStandardSignalSymbol));
    const char* indicationError = dlerror();
    if (handlers.standardIndication == nullptr || indicationError != nullptr) {
        handlers.standardIndication = nullptr;
        ALOGE("CMR signal bridge cannot resolve libril's %s: %s",
              kStandardSignalSymbol,
              indicationError == nullptr ? "symbol not found" : indicationError);
    }

    // Keep the NOLOAD handle for the process lifetime so both callbacks remain valid.
    return handlers;
}

const OriginalHandlers& GetOriginalHandlers() {
    static const OriginalHandlers handlers = ResolveOriginalHandlers();
    return handlers;
}

bool IsValidC00LteRsrp(int32_t rsrp) {
    return rsrp >= -140 && rsrp <= -44;
}

}  // namespace

int currentHwSignalStrength_1_1(int slot, int type, int serial, RIL_Errno error,
                                void* data, size_t size) {
    const OriginalHandlers& handlers = GetOriginalHandlers();
    if (handlers.privateSignal == nullptr) return -1;

    if (handlers.standardIndication != nullptr && error == RIL_E_SUCCESS &&
        data != nullptr && size == 16 * sizeof(int32_t)) {
        std::array<int32_t, 16> privateSignal;
        std::memcpy(privateSignal.data(), data, sizeof(privateSignal));
        if (IsValidC00LteRsrp(privateSignal[10])) {
            std::array<int32_t, 14> standardSignal;
            standardSignal.fill(INT_MAX);
            standardSignal[8] = privateSignal[10];
            standardSignal[9] = privateSignal[11];
            standardSignal[10] = privateSignal[12];

            const int result = handlers.standardIndication(
                    slot, kResponseUnsolicited, 0, RIL_E_SUCCESS,
                    standardSignal.data(), sizeof(standardSignal));
            if (result == 0) {
                static std::atomic_flag logged = ATOMIC_FLAG_INIT;
                if (!logged.test_and_set()) {
                    ALOGI("First CMR LTE signal indication forwarded to the standard RIL callback");
                }
            }
        }
    }

    // Preserve all original private callback arguments and payloads, including
    // errors and payloads whose format is not recognized by this bridge.
    return handlers.privateSignal(slot, type, serial, error, data, size);
}

}  // namespace radio
