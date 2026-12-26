/*
 * Copyright (c) 2020, 2021, Microsoft Corporation. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.
 *
 * This code is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * version 2 for more details (a copy is included in the LICENSE file that
 * accompanied this code).
 *
 * You should have received a copy of the GNU General Public License version
 * 2 along with this work; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 * or visit www.oracle.com if you need additional information or have any
 * questions.
 *
 */

#include "logging/log.hpp"
#include "runtime/os.hpp"
#include "runtime/vm_version.hpp"
#include "utilities/debug.hpp"
#include "utilities/population_count.hpp"

// Since PF_ARM_SVE_INSTRUCTIONS_AVAILABLE and related constants were added in
// Windows 11 (version 24H2) and in Windows Server 2025, we define them here for
// compatibility with older SDK versions.
#ifndef PF_ARM_SVE_INSTRUCTIONS_AVAILABLE
#define PF_ARM_SVE_INSTRUCTIONS_AVAILABLE 46
#endif

#ifndef PF_ARM_SVE2_INSTRUCTIONS_AVAILABLE
#define PF_ARM_SVE2_INSTRUCTIONS_AVAILABLE 47
#endif

#ifndef PF_ARM_SVE_BITPERM_INSTRUCTIONS_AVAILABLE
#define PF_ARM_SVE_BITPERM_INSTRUCTIONS_AVAILABLE 51
#endif

#ifndef PF_ARM_SHA3_INSTRUCTIONS_AVAILABLE
#define PF_ARM_SHA3_INSTRUCTIONS_AVAILABLE 64
#endif

#ifndef PF_ARM_SHA512_INSTRUCTIONS_AVAILABLE
#define PF_ARM_SHA512_INSTRUCTIONS_AVAILABLE 65
#endif

#ifndef PF_ARM_V82_FP16_INSTRUCTIONS_AVAILABLE
#define PF_ARM_V82_FP16_INSTRUCTIONS_AVAILABLE 67
#endif

// Assembly function to get SVE vector length using RDVL instruction
extern "C" int get_sve_vector_length();

int VM_Version::get_current_sve_vector_length() {
  assert(VM_Version::supports_sve(), "should not call this");
  return VM_Version::supports_sve() ? get_sve_vector_length() : 0;
}

int VM_Version::set_and_get_current_sve_vector_length(int length) {
  assert(VM_Version::supports_sve(), "should not call this");

  // Unlike Linux, Windows does not present a way to modify the VL (the
  // rationale is that the OS expects the application to use the maximum vector
  // length supported by the hardware), so we simply return the current VL.  If
  // the user sets `MaxVectorSize` that is not the same as the maximum possible
  // vector length, then the caller (`VM_Version::initialize()`) will print a
  // warning, set `MaxVectorSize` to the value returned by this function, and
  // move on.
  return VM_Version::supports_sve() ? get_sve_vector_length() : 0;
}

void VM_Version::get_os_cpu_info() {

  if (IsProcessorFeaturePresent(PF_ARM_V8_CRC32_INSTRUCTIONS_AVAILABLE)) {
    set_feature(CPU_CRC32);
  }
  if (IsProcessorFeaturePresent(PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE)) {
    set_feature(CPU_AES);
    set_feature(CPU_SHA1);
    set_feature(CPU_SHA2);
    set_feature(CPU_PMULL);
  }
  if (IsProcessorFeaturePresent(PF_ARM_VFP_32_REGISTERS_AVAILABLE)) {
    set_feature(CPU_ASIMD);
  }
  if (IsProcessorFeaturePresent(PF_ARM_V81_ATOMIC_INSTRUCTIONS_AVAILABLE)) {
    set_feature(CPU_LSE);
  }
  if (IsProcessorFeaturePresent(PF_ARM_SVE_INSTRUCTIONS_AVAILABLE)) {
    set_feature(CPU_SVE);
  }
  if (IsProcessorFeaturePresent(PF_ARM_SVE2_INSTRUCTIONS_AVAILABLE)) {
    set_feature(CPU_SVE2);
  }
  if (IsProcessorFeaturePresent(PF_ARM_SVE_BITPERM_INSTRUCTIONS_AVAILABLE)) {
    set_feature(CPU_SVEBITPERM);
  }
  if (IsProcessorFeaturePresent(PF_ARM_V82_FP16_INSTRUCTIONS_AVAILABLE)) {
    set_feature(CPU_FPHP);
    set_feature(CPU_ASIMDHP);
  }
  if (IsProcessorFeaturePresent(PF_ARM_SHA3_INSTRUCTIONS_AVAILABLE)) {
    set_feature(CPU_SHA3);
  }
  if (IsProcessorFeaturePresent(PF_ARM_SHA512_INSTRUCTIONS_AVAILABLE)) {
    set_feature(CPU_SHA512);
  }

  __int64 dczid_el0 = _ReadStatusReg(0x5807 /* ARM64_DCZID_EL0 */);

  if (!(dczid_el0 & 0x10)) {
    _zva_length = 4 << (dczid_el0 & 0xf);
  }

  {
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION buffer = nullptr;
    DWORD returnLength = 0;

    // See https://docs.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getlogicalprocessorinformation
    GetLogicalProcessorInformation(nullptr, &returnLength);
    assert(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Unexpected return from GetLogicalProcessorInformation");

    buffer = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION)os::malloc(returnLength, mtInternal);
    BOOL rc = GetLogicalProcessorInformation(buffer, &returnLength);
    assert(rc, "Unexpected return from GetLogicalProcessorInformation");

    _icache_line_size = _dcache_line_size = -1;
    for (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION ptr = buffer; ptr < buffer + returnLength / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION); ptr++) {
      switch (ptr->Relationship) {
      case RelationCache:
        // Cache data is in ptr->Cache, one CACHE_DESCRIPTOR structure for each cache.
        PCACHE_DESCRIPTOR Cache = &ptr->Cache;
        if (Cache->Level == 1) {
            _icache_line_size = _dcache_line_size = Cache->LineSize;
        }
        break;
      }
    }
    os::free(buffer);
  }

  {
    DWORD key_type = 0;
    uint64_t value = 0;
    DWORD value_size = sizeof(value);
    // Read registry value "CP 4000" which maps to MIDR_EL1.
    if ((RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "CP 4000",
                      RRF_RT_REG_QWORD, &key_type, &value, &value_size) == ERROR_SUCCESS) && (value_size == sizeof(value))) {
      _cpu = value >> 24 & 0xFF;
      _variant = value >> 20 & 0x0F;
      _model = value >> 4 & 0x0FFF;
      _revision = value & 0x0F;
    }
  }

  if (_cpu == 0) {
    char* buf = ::getenv("PROCESSOR_IDENTIFIER");
    if (buf && strstr(buf, "Ampere(TM)") != nullptr) {
      _cpu = CPU_AMCC;
    } else if (buf && strstr(buf, "Cavium Inc.") != nullptr) {
      _cpu = CPU_CAVIUM;
    } else if (buf && strstr(buf, "Qualcomm Technologies Inc") != nullptr) {
      _cpu = CPU_QUALCOMM;
    } else {
      log_info(os)("VM_Version: unknown CPU model");
    }

    if (_cpu) {
      SYSTEM_INFO si;
      GetSystemInfo(&si);
      _model = si.wProcessorLevel;
      _variant = (si.wProcessorRevision >> 8) & 0xFF; // Variant is the upper byte of wProcessorRevision
      _revision = si.wProcessorRevision & 0xFF; // Revision is the lower byte of wProcessorRevision
    }
  }
}

void VM_Version::get_os_cpu_topology(int& sockets, int& cores, int& threads) {
  DWORD length = 0;

  SetLastError(ERROR_SUCCESS);
  if (GetLogicalProcessorInformationEx(RelationAll, nullptr, &length) ||
      GetLastError() != ERROR_INSUFFICIENT_BUFFER || length == 0) {
    warning("Failed to compute the allocation size for processor topology");
    return;
  }

  char* buffer = (char*)os::malloc(length, mtInternal);
  if (buffer == nullptr) {
    warning("Failed to allocate memory for processor topology");
    return;
  }

  if (!GetLogicalProcessorInformationEx(RelationAll,
                                        (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)buffer,
                                        &length)) {
    warning("Failed to get the processor topology");
    os::free(buffer);
    return;
  }

  int num_sockets = 0;
  int num_cores = 0;
  int num_threads = 0;
  bool parse_ok = true;
  const DWORD header_size = static_cast<DWORD>(offsetof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor));
  const DWORD proc_base = header_size + static_cast<DWORD>(offsetof(PROCESSOR_RELATIONSHIP, GroupMask));

  DWORD offset = 0;
  while (offset < length) {
    if (header_size > length - offset) {
      parse_ok = false;
      break;
    }
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX info =
        (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(buffer + offset);
    if (info->Size < header_size || info->Size > length - offset) {
      parse_ok = false;
      break;
    }
    // Only count physical packages and cores; RelationNumaNode, RelationCache
    // and RelationGroup entries are ignored so NUMA topology does not affect counts.
    if (info->Relationship == RelationProcessorPackage) {
      num_sockets++;
      if (info->Size < proc_base) {
        parse_ok = false;
        break;
      }
      DWORD max_groups = (info->Size - proc_base) / sizeof(GROUP_AFFINITY);
      DWORD group_count = static_cast<DWORD>(info->Processor.GroupCount);
      if (group_count > max_groups) {
        parse_ok = false;
        break;
      }
      for (DWORD g = 0; g < group_count; g++) {
        num_threads += static_cast<int>(population_count(info->Processor.GroupMask[g].Mask));
      }
    } else if (info->Relationship == RelationProcessorCore) {
      num_cores++;
    }
    offset += info->Size;
  }

  if (parse_ok && num_threads > 0) {
    sockets = num_sockets;
    cores   = num_cores;
    threads = num_threads;
  } else {
    warning("Failed to parse the processor topology");
  }

  os::free(buffer);
}

void VM_Version::get_compatible_board(char *buf, int buflen) {
  assert(buf != nullptr, "invalid argument");
  assert(buflen >= 1, "invalid argument");
  wchar_t wbuf[256];
  DWORD size = sizeof(wbuf);
  if (RegGetValueW(HKEY_LOCAL_MACHINE,
                   L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                   L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, wbuf, &size) == ERROR_SUCCESS &&
      size > sizeof(wchar_t) && size <= sizeof(wbuf)) {
    wbuf[(size / sizeof(wchar_t)) - 1] = L'\0';
    int written = WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, buf, buflen, nullptr, nullptr);
    if (written > 1) {
      buf[buflen - 1] = '\0';
      return;
    }
  }
  *buf = '\0';
}
