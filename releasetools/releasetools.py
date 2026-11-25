#!/bin/env python3
#
# Copyright (C) 2021 The LineageOS Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

import common
import hashlib

MODEM_FW_PATCH = "cmr_c00_modem_fw_s007_s008.p"
MODEM_FW_TARGET = "EMMC:/dev/block/by-name/modem_fw:58720256:1e329e9f9216557b652e73929f7972a4f410b3f5"
MODEM_FW_SOURCE = "EMMC:/dev/block/by-name/modem_fw:58720256:ff65be2d8156160fd92499107f1dede339570d45"
MODEM_FW_S008_SHA1 = "1e329e9f9216557b652e73929f7972a4f410b3f5"
MODEM_FW_PARTITION_BYTES = 58720256
MODEM_FW_RANGE = "2,0,14336"
MODEM_FW_PATCH_SHA256 = "a6dd101baadb2c584537d1cede0ec832c131318e964bd53a39f801cace15914a"


def FullOTA_InstallEnd(info):
  OTA_InstallEnd(info)
  return

def FullOTA_Assertions(info):
  target_files_zip = GetTargetFilesZip(info)
  if ImageExists(target_files_zip, "RADIO", MODEM_FW_PATCH):
    CheckModemFirmwareSource(info)
  return

def IncrementalOTA_VerifyBegin(info):
  target_files_zip = GetTargetFilesZip(info)
  if ImageExists(target_files_zip, "RADIO", MODEM_FW_PATCH):
    CheckModemFirmwareSource(info)
  return

def IncrementalOTA_InstallEnd(info):
  OTA_InstallEnd(info)
  return

def GetTargetFilesZip(info):
  return getattr(info, "target_zip", None) or info.input_zip

def CheckModemFirmwareSource(info):
  info.script.AppendExtra(
      'if getprop("ro.boot.product.hardware.sku") == "CMR-AL09" then')
  info.script.PatchPartitionCheck(MODEM_FW_TARGET, MODEM_FW_SOURCE)
  AppendModemFirmwareSpaceCheck(info)
  info.script.AppendExtra("endif;")

def AppendModemFirmwareSpaceCheck(info):
  info.script.AppendExtra(
      'ifelse(range_sha1("/dev/block/by-name/modem_fw", "{}") == "{}", '
      '"t", apply_patch_space({}) || abort("Not enough space to update modem firmware."));'
      .format(MODEM_FW_RANGE, MODEM_FW_S008_SHA1, MODEM_FW_PARTITION_BYTES))

def GetModemFirmwarePatch(target_files_zip):
  data = target_files_zip.read("RADIO/" + MODEM_FW_PATCH)
  if hashlib.sha256(data).hexdigest() != MODEM_FW_PATCH_SHA256:
    raise ValueError("Unexpected CMR-AL09 S008 modem firmware patch")
  return data

def AddImage(info, target_files_zip, dir, basename, dest):
  data = target_files_zip.read(dir + "/" + basename)
  common.ZipWriteStr(info.output_zip, basename, data)
  info.script.Print("Patching {} image unconditionally...".format(dest.split('/')[-1]))
  info.script.AppendExtra('package_extract_file("%s", "%s");' % (basename, dest))

def ImageExists(target_files_zip, dir, basename):
  try:
    target_files_zip.getinfo(dir + "/" + basename)
    return True
  except KeyError:
    return False

def OTA_InstallEnd(info):
  target_files_zip = GetTargetFilesZip(info)
  if ImageExists(target_files_zip, "RADIO", "boot_ramdisk.img"):
    AddImage(info, target_files_zip, "RADIO", "boot_ramdisk.img",
             "/dev/block/by-name/ramdisk")
  AddImage(info, target_files_zip, "RADIO", "recovery_vendor.img",
           "/dev/block/by-name/recovery_vendor")

  if ImageExists(target_files_zip, "RADIO", MODEM_FW_PATCH):
    data = GetModemFirmwarePatch(target_files_zip)
    common.ZipWriteStr(info.output_zip, MODEM_FW_PATCH, data)
    info.script.AppendExtra(
        'if getprop("ro.boot.product.hardware.sku") == "CMR-AL09" then')
    AppendModemFirmwareSpaceCheck(info)
    info.script.Print("Patching CMR-AL09 modem firmware to S008...")
    info.script.PatchPartition(MODEM_FW_TARGET, MODEM_FW_SOURCE, MODEM_FW_PATCH)
    info.script.AppendExtra("endif;")
  return
