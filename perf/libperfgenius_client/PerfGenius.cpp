/*
 * Copyright (C) 2024 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "libperfgenius_client"

#include <android-base/logging.h>
#include <vector>

#include "PerfGenius.h"

int perfRequest(uint32_t dur, const std::vector<ClientPerfRequestInfo>&, uint64_t& handle) {
    LOG(INFO) << __func__ << ": dur: " << dur;
    handle = 0;
    return 0;
}

int perfRelease(uint64_t hdl) {
    LOG(INFO) << __func__ << ": hdl: " << hdl;
    return 0;
}

#if !defined(__LP64__)
// Older 32-bit clients use unsigned long. CMR's composer uses a 64-bit handle.
int perfRequest(uint32_t dur, const std::vector<ClientPerfRequestInfo>& requests,
                unsigned long& handle) {
    uint64_t wideHandle;
    int result = perfRequest(dur, requests, wideHandle);
    handle = static_cast<unsigned long>(wideHandle);
    return result;
}

int perfRelease(unsigned long handle) {
    return perfRelease(static_cast<uint64_t>(handle));
}
#endif
