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
#include <mutex>

#include "CmrSignal.h"
#include "Helpers.h"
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

std::mutex gIndicationMutex;
android::wp<android::hardware::radio::V1_4::IRadioIndication> gIndication;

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

bool IsValidC00WcdmaRscp(int32_t rscp) {
    return rscp >= -120 && rscp <= -24;
}

bool IsWcdmaTechnology(android::hardware::radio::V1_0::RadioTechnology rat) {
    using android::hardware::radio::V1_0::RadioTechnology;
    return rat == RadioTechnology::UMTS || rat == RadioTechnology::HSDPA ||
           rat == RadioTechnology::HSUPA || rat == RadioTechnology::HSPA ||
           rat == RadioTechnology::HSPAP;
}

bool HasValidLteRsrp(const android::hardware::radio::V1_0::LteSignalStrength& lte) {
    const int32_t rsrp = static_cast<int32_t>(lte.rsrp);
    return IsValidC00LteRsrp(rsrp) || (rsrp >= 44 && rsrp <= 140);
}

android::hardware::radio::V1_4::SignalStrength MakeCmrWcdmaSignalStrength(int rscpDbm) {
    using android::hardware::radio::V1_0::SignalStrength;
    SignalStrength unavailable = {
            {INT_MAX, INT_MAX, INT_MAX},
            {INT_MAX, INT_MAX},
            {INT_MAX, INT_MAX, INT_MAX},
            {INT_MAX, INT_MAX, INT_MAX, INT_MAX, INT_MAX, INT_MAX},
            {INT_MAX},
    };
    auto signal = Create1_4SignalStrength(unavailable);
    signal.wcdma.rscp = rscpDbm + 120;
    return signal;
}

}  // namespace

void SetWcdmaSignalIndication(
        const android::sp<android::hardware::radio::V1_4::IRadioIndication>& indication) {
    std::lock_guard lock(gIndicationMutex);
    gIndication = indication;
}

bool ConvertCmrWcdmaSignalStrength(
        const android::hardware::radio::V1_0::SignalStrength& legacy,
        android::hardware::radio::V1_0::RadioTechnology rat,
        android::hardware::radio::V1_4::SignalStrength& converted) {
    if (!IsWcdmaTechnology(rat)) return false;

    int32_t rscpDbm;
    static_assert(sizeof(rscpDbm) == sizeof(legacy.gw.signalStrength));
    std::memcpy(&rscpDbm, &legacy.gw.signalStrength, sizeof(rscpDbm));
    const bool validRscp = IsValidC00WcdmaRscp(rscpDbm);
    const bool validLteRsrp = HasValidLteRsrp(legacy.lte);

    if (!validRscp || validLteRsrp) {
        static std::atomic_flag logged = ATOMIC_FLAG_INIT;
        if (!logged.test_and_set()) {
            ALOGI("Unmatched CMR WCDMA legacy signal: gw=%d ber=%u LTE=%d/%u/%d",
                  rscpDbm, legacy.gw.bitErrorRate, static_cast<int32_t>(legacy.lte.rsrp),
                  legacy.lte.rsrq, legacy.lte.rssnr);
        }
        return false;
    }

    converted = MakeCmrWcdmaSignalStrength(rscpDbm);

    static std::atomic_flag logged = ATOMIC_FLAG_INIT;
    if (!logged.test_and_set()) {
        ALOGI("CMR WCDMA legacy signal converted: gw=%d ber=%u LTE=%d/%u/%d RSCP=%d dBm (%d ASU)",
              rscpDbm, legacy.gw.bitErrorRate, static_cast<int32_t>(legacy.lte.rsrp),
              legacy.lte.rsrq, legacy.lte.rssnr, rscpDbm, rscpDbm + 120);
    }
    return true;
}

namespace {

void ReportWcdmaRscp(int slot, int rscpAsu) {
    android::sp<android::hardware::radio::V1_4::IRadioIndication> indication;
    {
        std::lock_guard lock(gIndicationMutex);
        if (slot != 0) return;
        indication = gIndication.promote();
    }
    if (indication == nullptr) return;

    auto signal = MakeCmrWcdmaSignalStrength(rscpAsu - 120);
    auto result = indication->currentSignalStrength_1_4(
            android::hardware::radio::V1_0::RadioIndicationType::UNSOLICITED, signal);
    if (!result.isOk()) {
        ALOGW("CMR WCDMA signal indication failed");
    } else {
        static std::atomic_flag logged = ATOMIC_FLAG_INIT;
        if (!logged.test_and_set()) {
            ALOGI("First CMR WCDMA RSCP indication forwarded: %d dBm (%d ASU)",
                  rscpAsu - 120, rscpAsu);
        }
    }
}

}  // namespace

int currentHwSignalStrength_1_1(int slot, int type, int serial, RIL_Errno error,
                                void* data, size_t size) {
    const OriginalHandlers& handlers = GetOriginalHandlers();
    if (handlers.privateSignal == nullptr) return -1;

    if (error == RIL_E_SUCCESS && data != nullptr && size == 16 * sizeof(int32_t)) {
        std::array<int32_t, 16> privateSignal;
        std::memcpy(privateSignal.data(), data, sizeof(privateSignal));
        if (IsValidC00LteRsrp(privateSignal[10])) {
            if (handlers.standardIndication != nullptr) {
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
        } else if (IsValidC00WcdmaRscp(privateSignal[2])) {
            ReportWcdmaRscp(slot, privateSignal[2] + 120);
        }
    }

    // Preserve all original private callback arguments and payloads, including
    // errors and payloads whose format is not recognized by this bridge.
    return handlers.privateSignal(slot, type, serial, error, data, size);
}

}  // namespace radio
