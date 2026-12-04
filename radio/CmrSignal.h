/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <android/hardware/radio/1.4/IRadioIndication.h>
#include <android/hardware/radio/1.0/types.h>
#include <android/hardware/radio/1.4/types.h>
#include <utils/StrongPointer.h>

namespace radio {

void SetWcdmaSignalIndication(
        const android::sp<android::hardware::radio::V1_4::IRadioIndication>& indication);
bool ConvertCmrWcdmaSignalStrength(
        const android::hardware::radio::V1_0::SignalStrength& legacy,
        android::hardware::radio::V1_0::RadioTechnology rat,
        android::hardware::radio::V1_4::SignalStrength& converted);

}  // namespace radio
