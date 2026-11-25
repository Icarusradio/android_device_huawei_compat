// SPDX-License-Identifier: Apache-2.0

// The Android 9 hwbinder entry point used by Huawei hostapd was a no-op.
extern "C" void disableBackgroundScheduling(bool)
        asm("_ZN7android8hardware14IPCThreadState27disableBackgroundSchedulingEb");

void disableBackgroundScheduling(bool) {}
