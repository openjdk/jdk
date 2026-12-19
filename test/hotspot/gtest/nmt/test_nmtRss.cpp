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
 *
 */

#include "nmt/memTracker.hpp"
#include "nmt/nmtRss.hpp"
#include "runtime/os.hpp"
#include "unittest.hpp"



#ifdef LINUX
#include <sys/mman.h>

// A basic test. Reserve a range, touch in the middle, verify NMTRssSnapshot reports the middle as resident.
TEST_VM(NMTRssTest, test_resident) {
  if (!MemTracker::enabled()) {
    GTEST_SKIP() << "NMT not enabled";
  }

  const size_t size = 16 * M;
  const size_t total_size = 3 * size;
  char* base = os::reserve_memory(total_size, mtTest);
  ASSERT_NE(base, nullptr);
  char* middle  = base + size;
  ASSERT_TRUE(os::commit_memory(middle, size, false));

  NMTRssSnapshot before;
  before.collect();
  ASSERT_TRUE(before.is_valid());
  os::pretouch_memory(middle, middle + size);
  NMTRssSnapshot after;
  after.collect();
  ASSERT_TRUE(after.is_valid());

  os::release_memory(base, total_size);
  size_t delta = after.rss(mtTest) - before.rss(mtTest);
  EXPECT_GE(delta, size * 9 / 10); // swap tolerance, just in case
  EXPECT_LE(delta, size);
}

// Verify that a VMA containing multiple NMT regions results in proportional attribution of the VMA's RSS to each tag.
TEST_VM(NMTRssTest, proportional_split_of_single_vma) {
  if (!MemTracker::enabled()) {
    GTEST_SKIP() << "NMT not enabled";
  }
  const size_t page_size = os::vm_page_size();
  const size_t nmt_sizes[] = { 1 * page_size, 2 * page_size, 1 * page_size };
  const MemTag tags[] = { mtTest, mtTracing, mtLogging };
  const size_t vma_size = 4 * page_size;
  const size_t total_size = vma_size + 2 * page_size; // accounting for front & end guards

  // Add guards to ensure the kernel doesn't merge our target VMA with adjacent neighbours.
  // Otherwise the VMA's RSS may not be what we expect.
  char* front_guard_base = (char*)::mmap(nullptr, total_size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  ASSERT_NE(front_guard_base, (char*)MAP_FAILED);

  char* vma_base = front_guard_base + page_size;
  ASSERT_EQ(0, ::mprotect(vma_base, vma_size, PROT_READ | PROT_WRITE));

  // The entire target VMA is exactly overlapped by NMT regions
  char* p = vma_base;
  for (int i = 0; i < 3; i++) {
    MemTracker::record_virtual_memory_reserve_and_commit(p, nmt_sizes[i], CALLER_PC, tags[i]);
    p += nmt_sizes[i];
  }

  NMTRssSnapshot before;
  before.collect();
  ASSERT_TRUE(before.is_valid());
  // Entire target VMA is resident
  os::pretouch_memory(vma_base, vma_base + vma_size);
  NMTRssSnapshot after;
  after.collect();
  ASSERT_TRUE(after.is_valid());

  for (int i = 0; i < 3; i++) {
    size_t delta = after.rss(tags[i]) - before.rss(tags[i]);
    EXPECT_GE(delta, nmt_sizes[i] * 9 / 10);
    EXPECT_LE(delta, nmt_sizes[i]);
  }

  p = vma_base;
  for (int i = 0; i < 3; i++) {
    MemTracker::record_virtual_memory_release(p, nmt_sizes[i]);
    p += nmt_sizes[i];
  }
  ::munmap(front_guard_base, total_size);
}
#endif


