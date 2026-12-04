/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <android/hardware/radio/1.1/IRadio.h>

#include <string>

#include "Radio.h"

extern "C" android::status_t cmr_register_radio_1_4(
        android::hardware::radio::V1_1::IRadio* legacy,
        const std::string& serviceName) {
    using android::hardware::radio::implementation::Radio;
    using android::hardware::radio::V1_0::IRadio;

    android::sp<IRadio> realRadio =
            android::sp<IRadio>::fromExisting(static_cast<IRadio*>(legacy));
    android::sp<Radio> radio = android::sp<Radio>::make(
            realRadio, serviceName == "slot1" ? 1 : 0);
    return radio->registerAsService(serviceName);
}
