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

MODEM_FW_TARGET = "EMMC:/dev/block/by-name/modem_fw:58720256:1e329e9f9216557b652e73929f7972a4f410b3f5"
MODEM_FW_S008_SHA1 = "1e329e9f9216557b652e73929f7972a4f410b3f5"
MODEM_FW_PARTITION_BYTES = 58720256
MODEM_FW_RANGE = "2,0,14336"
MODEM_FW_PATCHES = (
    (
        "cmr_c00_modem_fw_329_s008.p",
        "EMMC:/dev/block/by-name/modem_fw:58720256:1155df622e21b0fc8632ce7a9bf5575b2e5f9ab0",
        "686ef9a6ec987dc5358adbcbe09d5827eb142da3b14bd082bef23c547ba35241",
    ),
    (
        "cmr_c00_modem_fw_s007_s008.p",
        "EMMC:/dev/block/by-name/modem_fw:58720256:ff65be2d8156160fd92499107f1dede339570d45",
        "a6dd101baadb2c584537d1cede0ec832c131318e964bd53a39f801cace15914a",
    ),
    (
        "cmr_c432_modem_fw_to_c00_s008.p",
        "EMMC:/dev/block/by-name/modem_fw:58720256:7adadb0f98bfd9be83f30c5d0b5cb4936ebc75c3",
        "7841e62f46a4216c0c476ac17b3f6d9240ed471fcec0f5ddfbcca986c53c57e6",
    ),
)


def FullOTA_InstallEnd(info):
  OTA_InstallEnd(info)
  return

def FullOTA_Assertions(info):
  target_files_zip = GetTargetFilesZip(info)
  patches = GetModemFirmwarePatches(target_files_zip)
  if patches:
    CheckModemFirmwareSource(info, patches)
  return

def IncrementalOTA_VerifyBegin(info):
  target_files_zip = GetTargetFilesZip(info)
  patches = GetModemFirmwarePatches(target_files_zip)
  if patches:
    CheckModemFirmwareSource(info, patches)
  return

def IncrementalOTA_InstallEnd(info):
  OTA_InstallEnd(info)
  return

def GetTargetFilesZip(info):
  return getattr(info, "target_zip", None) or info.input_zip

def CheckModemFirmwareSource(info, patches):
  source_checks = [
      'patch_partition_check("{}", "{}")'.format(MODEM_FW_TARGET, source)
      for _, source, _ in patches
  ]
  info.script.AppendExtra(
      'if getprop("ro.boot.product.hardware.sku") == "CMR-AL09" then')
  info.script.AppendExtra(
      'ifelse({}, "t", abort("E3005: modem_fw does not match a supported source or S008."));'
      .format(" || ".join(source_checks)))
  AppendModemFirmwareSpaceCheck(info)
  info.script.AppendExtra("endif;")

def AppendModemFirmwareSpaceCheck(info):
  info.script.AppendExtra(
      'ifelse(range_sha1("/dev/block/by-name/modem_fw", "{}") == "{}", '
      '"t", apply_patch_space({}) || abort("Not enough space to update modem firmware."));'
      .format(MODEM_FW_RANGE, MODEM_FW_S008_SHA1, MODEM_FW_PARTITION_BYTES))

def GetModemFirmwarePatches(target_files_zip):
  patches = []
  for name, source, expected_sha256 in MODEM_FW_PATCHES:
    if not ImageExists(target_files_zip, "RADIO", name):
      continue
    data = target_files_zip.read("RADIO/" + name)
    if hashlib.sha256(data).hexdigest() != expected_sha256:
      raise ValueError("Unexpected CMR-AL09 modem firmware patch: " + name)
    patches.append((name, source, data))
  return patches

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

  patches = GetModemFirmwarePatches(target_files_zip)
  if patches:
    for name, _, data in patches:
      common.ZipWriteStr(info.output_zip, name, data)
    info.script.AppendExtra(
        'if getprop("ro.boot.product.hardware.sku") == "CMR-AL09" then')
    info.script.AppendExtra(
        'if range_sha1("/dev/block/by-name/modem_fw", "{}") != "{}" then'
        .format(MODEM_FW_RANGE, MODEM_FW_S008_SHA1))
    info.script.AppendExtra(
        'apply_patch_space({}) || abort("Not enough space to update modem firmware.");'
        .format(MODEM_FW_PARTITION_BYTES))
    info.script.Print("Patching CMR-AL09 modem firmware to S008...")
    for index, (name, source, _) in enumerate(patches):
      if index:
        info.script.AppendExtra("else")
      info.script.AppendExtra(
          'if patch_partition_check("{}", "{}") then'
          .format(MODEM_FW_TARGET, source))
      info.script.PatchPartition(MODEM_FW_TARGET, source, name)
    info.script.AppendExtra(
        'else abort("E3005: modem_fw does not match a supported source.");')
    for _ in patches:
      info.script.AppendExtra("endif;")
    info.script.AppendExtra("endif;")
    info.script.AppendExtra("endif;")
  return
