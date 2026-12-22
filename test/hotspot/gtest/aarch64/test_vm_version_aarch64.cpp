/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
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
 */

#if defined(AARCH64) && !defined(ZERO)

#include "memory/allocation.hpp"
#include "runtime/vm_version.hpp"
#include "unittest.hpp"

#include <string.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

TEST_VM(VM_Version_aarch64, cpu_information) {
  VM_Version::initialize_cpu_information();

  int sockets = VM_Version::number_of_sockets();
  int cores   = VM_Version::number_of_cores();
  int threads = VM_Version::number_of_threads();

  EXPECT_GE(sockets, 1);
  EXPECT_GE(cores, sockets);
  EXPECT_GE(threads, cores);

  const char* name = VM_Version::cpu_name();
  ASSERT_NE(name, nullptr);
  EXPECT_NE(strstr(name, "AArch64"), nullptr) << "cpu_name=" << name;
  FREE_C_HEAP_ARRAY(name);

  const char* desc = VM_Version::cpu_description();
  ASSERT_NE(desc, nullptr);
  EXPECT_NE(strstr(desc, "AArch64"), nullptr) << "cpu_description=" << desc;
  EXPECT_NE(strncmp(desc, "AArch64  ", 9), 0) << "cpu_description=" << desc;

#ifdef __APPLE__
  auto query_sysctl_int = [](const char* key) {
    int val = 0;
    size_t len = sizeof(val);
    return (sysctlbyname(key, &val, &len, nullptr, 0) == 0 && len == sizeof(val)) ? val : 0;
  };

  int expected_sockets = query_sysctl_int("hw.packages");
  int expected_cores   = query_sysctl_int("hw.physicalcpu");
  int expected_threads = query_sysctl_int("hw.logicalcpu");
  if (expected_sockets > 0 && expected_cores >= expected_sockets && expected_threads >= expected_cores) {
    EXPECT_EQ(sockets, expected_sockets);
    EXPECT_EQ(cores, expected_cores);
    EXPECT_EQ(threads, expected_threads);
  }

  char brand[256] = {};
  size_t blen = sizeof(brand);
  if (sysctlbyname("machdep.cpu.brand_string", brand, &blen, nullptr, 0) == 0 && blen > 1) {
    brand[sizeof(brand) - 1] = '\0';
    size_t slen = strlen(brand);
    while (slen > 0 && brand[slen - 1] == ' ') {
      brand[--slen] = '\0';
    }
    if (brand[0] != '\0') {
      EXPECT_NE(strstr(desc, brand), nullptr) << "brand=" << brand << ", desc=" << desc;
    }
  }
#endif

  FREE_C_HEAP_ARRAY(desc);
}

#endif // defined(AARCH64) && !defined(ZERO)
