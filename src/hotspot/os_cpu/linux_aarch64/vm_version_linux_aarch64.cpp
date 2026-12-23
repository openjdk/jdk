/*
 * Copyright (c) 2006, 2026, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2014, 2020, Red Hat Inc. All rights reserved.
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

#include "runtime/os.hpp"
#include "runtime/os.inline.hpp"
#include "runtime/vm_version.hpp"
#include "utilities/growableArray.hpp"

#include <asm/hwcap.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <sys/auxv.h>
#include <sys/prctl.h>

// IC IVAU trap probe.
// Defined in ic_ivau_probe_linux_aarch64.S.
extern "C" int ic_ivau_probe(void);

#ifndef HWCAP_AES
#define HWCAP_AES   (1<<3)
#endif

#ifndef HWCAP_PMULL
#define HWCAP_PMULL (1<<4)
#endif

#ifndef HWCAP_SHA1
#define HWCAP_SHA1  (1<<5)
#endif

#ifndef HWCAP_SHA2
#define HWCAP_SHA2  (1<<6)
#endif

#ifndef HWCAP_CRC32
#define HWCAP_CRC32 (1<<7)
#endif

#ifndef HWCAP_ATOMICS
#define HWCAP_ATOMICS (1<<8)
#endif

#ifndef HWCAP_DCPOP
#define HWCAP_DCPOP (1<<16)
#endif

#ifndef HWCAP_SHA3
#define HWCAP_SHA3 (1 << 17)
#endif

#ifndef HWCAP_SHA512
#define HWCAP_SHA512 (1 << 21)
#endif

#ifndef HWCAP_SVE
#define HWCAP_SVE (1 << 22)
#endif

#ifndef HWCAP_SB
#define HWCAP_SB (1 << 29)
#endif

#ifndef HWCAP_PACA
#define HWCAP_PACA (1 << 30)
#endif

#ifndef HWCAP_FPHP
#define HWCAP_FPHP (1<<9)
#endif

#ifndef HWCAP_ASIMDHP
#define HWCAP_ASIMDHP (1<<10)
#endif

#ifndef HWCAP2_SVE2
#define HWCAP2_SVE2 (1 << 1)
#endif

#ifndef HWCAP2_SVEBITPERM
#define HWCAP2_SVEBITPERM (1 << 4)
#endif

#ifndef HWCAP2_ECV
#define HWCAP2_ECV (1 << 19)
#endif

#ifndef HWCAP2_WFXT
#define HWCAP2_WFXT (1u << 31)
#endif
#ifndef PR_SVE_GET_VL
// For old toolchains which do not have SVE related macros defined.
#define PR_SVE_SET_VL   50
#define PR_SVE_GET_VL   51
#endif

int VM_Version::get_current_sve_vector_length() {
  assert(VM_Version::supports_sve(), "should not call this");
  return prctl(PR_SVE_GET_VL);
}

int VM_Version::set_and_get_current_sve_vector_length(int length) {
  assert(VM_Version::supports_sve(), "should not call this");
  int new_length = prctl(PR_SVE_SET_VL, length);
  return new_length;
}

static uint64_t check_feature(uint64_t hwcap, uint64_t feature_bit_mask, uint64_t hwcap_bitmask) {
  if (hwcap & hwcap_bitmask) {
    return feature_bit_mask;
  } else {
    return 0;
  }
}

void VM_Version::get_os_cpu_info() {

  uint64_t auxv = getauxval(AT_HWCAP);
  uint64_t auxv2 = getauxval(AT_HWCAP2);

  _features =
      check_feature(auxv,  BIT_MASK(CPU_FP),         HWCAP_FP) |
      check_feature(auxv,  BIT_MASK(CPU_ASIMD),      HWCAP_ASIMD) |
      check_feature(auxv,  BIT_MASK(CPU_EVTSTRM),    HWCAP_EVTSTRM) |
      check_feature(auxv,  BIT_MASK(CPU_AES),        HWCAP_AES) |
      check_feature(auxv,  BIT_MASK(CPU_PMULL),      HWCAP_PMULL) |
      check_feature(auxv,  BIT_MASK(CPU_SHA1),       HWCAP_SHA1) |
      check_feature(auxv,  BIT_MASK(CPU_SHA2),       HWCAP_SHA2) |
      check_feature(auxv,  BIT_MASK(CPU_CRC32),      HWCAP_CRC32) |
      check_feature(auxv,  BIT_MASK(CPU_LSE),        HWCAP_ATOMICS) |
      check_feature(auxv,  BIT_MASK(CPU_FPHP),       HWCAP_FPHP) |
      check_feature(auxv,  BIT_MASK(CPU_ASIMDHP),    HWCAP_ASIMDHP) |
      check_feature(auxv,  BIT_MASK(CPU_DCPOP),      HWCAP_DCPOP) |
      check_feature(auxv,  BIT_MASK(CPU_SHA3),       HWCAP_SHA3) |
      check_feature(auxv,  BIT_MASK(CPU_SHA512),     HWCAP_SHA512) |
      check_feature(auxv,  BIT_MASK(CPU_SVE),        HWCAP_SVE) |
      check_feature(auxv,  BIT_MASK(CPU_SB),         HWCAP_SB) |
      check_feature(auxv,  BIT_MASK(CPU_PACA),       HWCAP_PACA) |
      check_feature(auxv2, BIT_MASK(CPU_SVEBITPERM), HWCAP2_SVEBITPERM) |
      check_feature(auxv2, BIT_MASK(CPU_SVE2),       HWCAP2_SVE2) |
      // The synthetic CPU_A53MAC flag is set in VM_Version::initialize() because
      // there is no corresponding HWCAP flag.
      check_feature(auxv2, BIT_MASK(CPU_ECV),        HWCAP2_ECV) |
      check_feature(auxv2, BIT_MASK(CPU_WFXT),       HWCAP2_WFXT);

  uint64_t ctr_el0;
  uint64_t dczid_el0;
  __asm__ (
    "mrs %0, CTR_EL0\n"
    "mrs %1, DCZID_EL0\n"
    : "=r"(ctr_el0), "=r"(dczid_el0)
  );

  _icache_line_size = (1 << (ctr_el0 & 0x0f)) * 4;
  _dcache_line_size = (1 << ((ctr_el0 >> 16) & 0x0f)) * 4;
  _cache_idc_enabled = ((ctr_el0 >> 28) & 0x1) != 0;
  _cache_dic_enabled = ((ctr_el0 >> 29) & 0x1) != 0;

  // Probe whether IC IVAU is trapped.
  // Must run before VM_Version::initialize() sets NeoverseN1ICacheErratumMitigation.
  _ic_ivau_trapped = (ic_ivau_probe() == 1);

  if (!(dczid_el0 & 0x10)) {
    _zva_length = 4 << (dczid_el0 & 0xf);
  }

  if (FILE *f = os::fopen("/proc/cpuinfo", "r")) {
    // need a large buffer as the flags line may include lots of text
    char buf[1024], *p;
    while (fgets(buf, sizeof (buf), f) != nullptr) {
      if ((p = strchr(buf, ':')) != nullptr) {
        long v = strtol(p+1, nullptr, 0);
        if (strncmp(buf, "CPU implementer", sizeof "CPU implementer" - 1) == 0) {
          _cpu = v;
        } else if (strncmp(buf, "CPU variant", sizeof "CPU variant" - 1) == 0) {
          _variant = v;
        } else if (strncmp(buf, "CPU part", sizeof "CPU part" - 1) == 0) {
          if (_model != v)  _model2 = _model;
          _model = v;
        } else if (strncmp(buf, "CPU revision", sizeof "CPU revision" - 1) == 0) {
          _revision = v;
        } else if (strncmp(buf, "flags", sizeof("flags") - 1) == 0) {
          if (strstr(p+1, "dcpop")) {
            guarantee(supports_feature(CPU_DCPOP), "dcpop availability should be consistent");
          }
        }
      }
    }
    fclose(f);
  }
}

static bool read_fully(const char *fname, char *buf, size_t buflen) {
  assert(buf != nullptr, "invalid argument");
  assert(buflen >= 1, "invalid argument");
  int fd = os::open(fname, O_RDONLY, 0);
  if (fd != -1) {
    PRAGMA_DIAG_PUSH
    PRAGMA_NONNULL_IGNORED
    // Suppress false positive gcc warning, which may be an example of
    // https://gcc.gnu.org/bugzilla/show_bug.cgi?id=87489
    // The warning also hasn't been seen with vanilla gcc release, so may also
    // involve some distro-specific gcc patch.
    ssize_t read_sz = ::read(fd, buf, buflen);
    PRAGMA_DIAG_POP
    ::close(fd);

    // Skip if the contents is just "\n" because some machine only sets
    // '\n' to the board name.
    // (e.g. esys/devices/virtual/dmi/id/board_name)
    if (read_sz > 0 && !(read_sz == 1 && *buf == '\n')) {
      // Replace '\0' to ' '
      for (char *ch = buf; ch < buf + read_sz - 1; ch++) {
        if (*ch == '\0') {
          *ch = ' ';
        }
      }
      buf[read_sz - 1] = '\0';
      return true;
    }
  }
  *buf = '\0';
  return false;
}

static bool read_sysfs_file(const char* fname, char* buf, size_t buflen) {
  assert(buf != nullptr && buflen >= 2, "invalid argument");
  int fd = os::open(fname, O_RDONLY, 0);
  if (fd == -1) {
    return false;
  }
  ssize_t n;
  do {
    n = ::read(fd, buf, buflen - 1);
  } while (n == -1 && errno == EINTR);
  ::close(fd);
  if (n <= 0) {
    return false;
  }
  buf[n] = '\0';
  return true;
}

// Reads a non-negative decimal integer from a sysfs topology file.
// When allow_list_delim is false, expects a single integer (e.g. physical_package_id
// such as "0\n"; negative values like "-1\n" are rejected).
// When allow_list_delim is true, expects a sorted CPU list (e.g. core_cpus_list or
// thread_siblings_list such as "0\n", "0,4\n", or "0-1\n") and returns its first CPU id.
static bool read_first_nonneg_int(const char* fname, bool allow_list_delim, int& result) {
  char buf[64];
  if (!read_sysfs_file(fname, buf, sizeof(buf))) {
    return false;
  }
  if (!isdigit(static_cast<unsigned char>(buf[0]))) {
    return false;
  }
  errno = 0;
  char* end = nullptr;
  long val = strtol(buf, &end, 10);
  if (errno != 0 || end == buf || val < 0 || val > INT_MAX) {
    return false;
  }
  char delim = *end;
  bool valid_delim = (delim == '\0' || delim == '\n') ||
                     (allow_list_delim && (delim == '-' || delim == ','));
  if (!valid_delim) {
    return false;
  }
  result = (int)val;
  return true;
}

static void add_unique(GrowableArrayCHeap<int, mtInternal>& values, int val) {
  for (int i = 0; i < values.length(); i++) {
    if (values.at(i) == val) {
      return;
    }
  }
  values.append(val);
}

static bool parse_nonneg_int_stream(FILE* f, int& value, int& next_ch) {
  int ch = fgetc(f);
  if (ch == EOF || !isdigit(ch)) {
    return false;
  }
  int64_t val = 0;
  while (ch != EOF && isdigit(ch)) {
    val = val * 10 + (ch - '0');
    if (val > 1024 * 1024) {
      return false;
    }
    ch = fgetc(f);
  }
  value = (int)val;
  next_ch = ch;
  return true;
}

void VM_Version::get_os_cpu_topology(int& sockets, int& cores, int& threads) {
  FILE* f = os::fopen("/sys/devices/system/cpu/online", "r");
  if (f == nullptr) {
    return;
  }

  GrowableArrayCHeap<int, mtInternal> unique_pkgs;
  GrowableArrayCHeap<int, mtInternal> unique_cores;
  int num_threads = 0;
  int prev_end = -1;
  bool parse_ok = true;
  bool all_pkgs_valid = true;
  bool all_cores_valid = true;

  for (;;) {
    int start = 0;
    int ch = EOF;
    if (!parse_nonneg_int_stream(f, start, ch)) {
      parse_ok = false;
      break;
    }
    int end = start;
    if (ch == '-') {
      if (!parse_nonneg_int_stream(f, end, ch)) {
        parse_ok = false;
        break;
      }
    }
    if (start <= prev_end || end < start) {
      parse_ok = false;
      break;
    }
    prev_end = end;

    for (int cpu = start; cpu <= end; cpu++) {
      num_threads++;

      char path[128];
      if (all_pkgs_valid) {
        int pkg_id = -1;
        os::snprintf_checked(path, sizeof(path),
                             "/sys/devices/system/cpu/cpu%d/topology/physical_package_id", cpu);
        if (read_first_nonneg_int(path, false, pkg_id)) {
          add_unique(unique_pkgs, pkg_id);
        } else {
          all_pkgs_valid = false;
        }
      }

      if (all_cores_valid) {
        int first_core_cpu = -1;
        os::snprintf_checked(path, sizeof(path),
                             "/sys/devices/system/cpu/cpu%d/topology/core_cpus_list", cpu);
        bool has_core = read_first_nonneg_int(path, true, first_core_cpu);
        if (!has_core) {
          os::snprintf_checked(path, sizeof(path),
                               "/sys/devices/system/cpu/cpu%d/topology/thread_siblings_list", cpu);
          has_core = read_first_nonneg_int(path, true, first_core_cpu);
        }
        if (has_core) {
          add_unique(unique_cores, first_core_cpu);
        } else {
          all_cores_valid = false;
        }
      }
    }

    if (ch == ',') {
      continue;
    }
    if (ch == '\n') {
      ch = fgetc(f);
    }
    if (ch != EOF) {
      parse_ok = false;
    }
    break;
  }

  if (ferror(f)) {
    parse_ok = false;
  }
  fclose(f);

  if (parse_ok && num_threads > 0) {
    threads = num_threads;
    if (all_cores_valid) {
      cores = unique_cores.length();
    }
    if (all_pkgs_valid) {
      sockets = unique_pkgs.length();
    }
  }
}

void VM_Version::get_compatible_board(char *buf, int buflen) {
  const char *board_name_file_list[] = {
    "/proc/device-tree/compatible",
    "/sys/devices/virtual/dmi/id/board_name",
    "/sys/devices/virtual/dmi/id/product_name",
    nullptr
  };

  for (const char **fname = board_name_file_list; *fname != nullptr; fname++) {
    if (read_fully(*fname, buf, buflen)) {
      return;
    }
  }
}
