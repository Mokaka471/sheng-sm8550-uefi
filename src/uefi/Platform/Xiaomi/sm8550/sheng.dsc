## @file
#  Xiaomi Pad 6S Pro 12.4 (sheng / SM8550) Platform Description File
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

[Defines]
  VENDOR_NAME                    = Xiaomi
  PLATFORM_NAME                  = sheng
  PLATFORM_GUID                  = 7fb170ac-58df-4134-8766-82478741f5f8
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/$(PLATFORM_NAME)
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Platform/Qualcomm/sm8550/sm8550.fdf
  DEVICE_DXE_FV_COMPONENTS       = Platform/Xiaomi/sm8550/sheng.fdf.inc

!include Platform/Qualcomm/sm8550/sm8550.dsc

[BuildOptions.common]
  GCC:*_*_AARCH64_CC_FLAGS = -DENABLE_SIMPLE_INIT

[LibraryClasses.common]
  PlatformMemoryMapLib|Platform/Xiaomi/sm8550/Library/sheng/PlatformMemoryMapLib/PlatformMemoryMapLib.inf

[PcdsFixedAtBuild.common]
  gEfiMdePkgTokenSpaceGuid.PcdPlatformBootTimeOut|0
  # -------------------------------------------------------------------------
  # Display Panel: Xiaomi N81A — 3048 x 2032 px, Dual-DSI Video Mode
  # Framebuffer: cont_splash_region (0xB8000000, 43MB)
  # -------------------------------------------------------------------------
  gQcomTokenSpaceGuid.PcdMipiFrameBufferAddress|0xB8000000
  gQcomTokenSpaceGuid.PcdMipiFrameBufferWidth|3048
  gQcomTokenSpaceGuid.PcdMipiFrameBufferHeight|2032
  gQcomTokenSpaceGuid.PcdMipiFrameBufferPixelBpp|32

  # SimpleInit GUI DPI
  gSimpleInitTokenSpaceGuid.PcdGuiDefaultDPI|294

  # Device Identification
  gRenegadePkgTokenSpaceGuid.PcdDeviceVendor|"Xiaomi"
  gRenegadePkgTokenSpaceGuid.PcdDeviceProduct|"Xiaomi Pad 6S Pro"
  gRenegadePkgTokenSpaceGuid.PcdDeviceCodeName|"sheng"

  # -------------------------------------------------------------------------
  # Memory Layout Relocation for sheng:
  # Avoid ADSP/SLPI collision (0x9EA00000 - 0xA3080000)
  # Move UEFI core regions to the continuous usable region (0xA7400000 - 0xB8000000)
  # -------------------------------------------------------------------------
  gArmTokenSpaceGuid.PcdCpuVectorBaseAddress|0xA7400000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackBase|0xA7410000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackSize|0x00040000
  gQcomTokenSpaceGuid.PcdUefiMemPoolBase|0xA7500000
  gQcomTokenSpaceGuid.PcdUefiMemPoolSize|0x0A000000
