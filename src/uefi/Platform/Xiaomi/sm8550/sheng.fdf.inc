## @file
#  Per-device DXE firmware volumes for Xiaomi Pad 6S Pro 12.4 (sheng / SM8550)
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

# -----------------------------------------------------------------------
# Essential ACPI Tables for Clean & Rock-Solid Windows ARM64 Boot
# -----------------------------------------------------------------------
FILE FREEFORM = 7E374E25-8E01-4FEE-87F2-390C23C606CD {
  SECTION RAW = Platform/Xiaomi/sm8550/AcpiTables/DSDT.aml
  SECTION RAW = Silicon/Qualcomm/sm8550/AcpiTables/APIC.aml
  SECTION RAW = Silicon/Qualcomm/sm8550/AcpiTables/FACP.aml
  SECTION RAW = Silicon/Qualcomm/sm8550/AcpiTables/GTDT.aml
  SECTION RAW = Silicon/Qualcomm/sm8550/AcpiTables/PPTT.aml
  SECTION RAW = Platform/Xiaomi/sm8550/AcpiTables/SSDT-PEP0.aml
  SECTION UI = "AcpiTables"
}

# -----------------------------------------------------------------------
