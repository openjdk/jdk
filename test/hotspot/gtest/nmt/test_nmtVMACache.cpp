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

#include "memory/resourceArea.hpp"
#include "nmt/nmtVMACache.hpp"
#include "utilities/bitMap.inline.hpp"
#include "unittest.hpp"

static const int MAX_INTERSECTIONS = 16;

namespace {
  struct Intersection {
    const void* from;
    const void* to;
    MemTag tag;
  };

  // Populates the given array with intersections between NMT regions in the cache and from/to. Returns the count found.
  int collect_intersections(const CachedNMTInformation& cache, uintptr_t from, uintptr_t to, Intersection* intersections){
    int count = 0;
    cache.visit_intersections((const void*)from, (const void*)to, [&](const void* start, const void* end, MemTag tag) {
      if (count < MAX_INTERSECTIONS) {
        intersections[count] = {start, end, tag};
      }
      count++;
    });
    return count;
  }

  void check_intersection(const Intersection& intersection, uintptr_t from, uintptr_t to, MemTag tag) {
    EXPECT_EQ(intersection.from, (const void*)from);
    EXPECT_EQ(intersection.to, (const void*)to);
    EXPECT_EQ(intersection.tag, tag);
  }
}

// Check that the NMT cache properly handles NMT regions that span multiple VMAs.
TEST_VM(NMTVMACacheTest, test_lookup_split_region) {
  CachedNMTInformation cache;
  // Add a couple NMT regions to the cache. The mtThreadStack NMT region spans 2 VMAs.
  cache.add((const void*)0x1000, (const void*)0x101000, mtThreadStack);
  cache.add((const void*)0x200000, (const void*)0x300000, mtGC);

  ResourceMark rm;

  // Simulate inspection of guard page VMA
  {
    ResourceBitMap bm(mt_number_of_tags);
    cache.lookup((const void*)0x1000, (const void*)0x2000, bm);
    EXPECT_TRUE(bm.at((BitMap::idx_t)mtThreadStack));
  }
  // Simulate inspection of thread stack VMA
  {
    ResourceBitMap bm(mt_number_of_tags);
    cache.lookup((const void*)0x2000, (const void*)0x101000, bm);
    EXPECT_TRUE(bm.at((BitMap::idx_t)mtThreadStack)) << "VMA should still be tagged mtThreadStack";
  }
  // Simulate inspection of VMA used by GC corresponding to the next NMT region in the cache.
  {
    ResourceBitMap bm(mt_number_of_tags);
    cache.lookup((const void*)0x200000, (const void*)0x300000, bm);
    EXPECT_TRUE(bm.at((BitMap::idx_t)mtGC));
  }
}

// Check the case where multiple NMT regions overlap the same VMA
TEST_VM(NMTVMACacheTest, test_one_vma_many_nmt) {
  CachedNMTInformation cache;
  cache.add((const void*)0x1000, (const void*)0x2000, mtTracing);
  cache.add((const void*)0x2000, (const void*)0x4000, mtTest);
  cache.add((const void*)0x4000, (const void*)0x7000, mtGC);

  Intersection intersections[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x1000, 0x7000, intersections), 3);
  check_intersection(intersections[0], 0x1000, 0x2000, mtTracing);
  check_intersection(intersections[1], 0x2000, 0x4000, mtTest);
  check_intersection(intersections[2], 0x4000, 0x7000, mtGC);
}

// Check the case where the NMT region extends beyond the VMA
TEST_VM(NMTVMACacheTest, test_ensure_clamped) {
  CachedNMTInformation cache;
  cache.add((const void*)0x1000, (const void*)0x5000, mtTest);

  Intersection intersections[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x2000, 0x3000, intersections), 1);
  check_intersection(intersections[0], 0x2000, 0x3000, mtTest);
}

// Check the case where multiple VMAs overlap the same NMT region
TEST_VM(NMTVMACacheTest, test_one_nmt_many_vma) {
  CachedNMTInformation cache;
  cache.add((const void*)0x1000, (const void*)0x5000, mtTest);

  Intersection i1[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x1000, 0x3000, i1), 1);
  check_intersection(i1[0], 0x1000, 0x3000, mtTest);

  Intersection i2[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x3000, 0x5000, i2), 1);
  check_intersection(i2[0], 0x3000, 0x5000, mtTest);
}

//Check the case where the VMA has no associated NMT region
TEST_VM(NMTVMACacheTest, test_one_vma_no_nmt) {
  CachedNMTInformation cache;

  Intersection intersections[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x1000, 0x2000, intersections), 0);
}

// Tests the case where there is a VMA untracked by NMT sandwiched between tracked VMAs.
TEST_VM(NMTVMACacheTest, test_untracked_vma_tracked_vma) {
  CachedNMTInformation cache;
  cache.add((const void*)0x1000, (const void*)0x2000, mtTest);
  cache.add((const void*)0x5000, (const void*)0x6000, mtTest);

  Intersection i1[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x1000, 0x2000, i1), 1);
  check_intersection(i1[0], 0x1000, 0x2000, mtTest);

  // This VMA is untracked by NMT
  Intersection i2[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x2000, 0x4000, i2), 0);

  Intersection i3[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x4000, 0x6000, i3), 1);
  check_intersection(i3[0], 0x5000, 0x6000, mtTest);
}

// Tests the case where there is a VMA untracked by NMT sandwiched between tracked VMAs.
TEST_VM(NMTVMACacheTest, test_nmt_regions_skipped) {
  CachedNMTInformation cache;
  // This first region is completely non-resident, and should get skipped properly.
  cache.add((const void*)0x1000, (const void*)0x2000, mtTest);
  cache.add((const void*)0x5000, (const void*)0x6000, mtTest);

  Intersection intersections[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x4000, 0x6000, intersections), 1);
  check_intersection(intersections[0], 0x5000, 0x6000, mtTest);
}

// Check the case where there is an untracked VMA beyond the last NMT region in the cache.
TEST_VM(NMTVMACacheTest, test_vma_beyond_last_nmt) {
  CachedNMTInformation cache;
  cache.add((const void*)0x1000, (const void*)0x2000, mtTest);

  Intersection intersections[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x1000, 0x2000, intersections), 1);
  check_intersection(intersections[0], 0x1000, 0x2000, mtTest);
  ASSERT_EQ(collect_intersections(cache, 0x3000, 0x4000, intersections), 0);
}

// Check the case where there is an out of order VMA.
TEST_VM(NMTVMACacheTest, test_out_of_order_vma) {
  CachedNMTInformation cache;
  cache.add((const void*)0x1000, (const void*)0x2000, mtTest);
  cache.add((const void*)0x3000, (const void*)0x4000, mtTest);

  Intersection i1[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x3000, 0x4000, i1), 1);
  check_intersection(i1[0], 0x3000, 0x4000, mtTest);

  Intersection i2[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x1000, 0x2000, i2), 1);
  check_intersection(i2[0], 0x1000, 0x2000, mtTest);
}

// Check the case where there is an out of order VMA overlapping the previous NMT region and the next one
TEST_VM(NMTVMACacheTest, test_double_overlapping_out_of_order_vma) {
  CachedNMTInformation cache;
  cache.add((const void*)0x1000, (const void*)0x2000, mtTest);
  cache.add((const void*)0x3000, (const void*)0x4000, mtTest);

  Intersection i1[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x1000, 0x2000, i1), 1);
  check_intersection(i1[0], 0x1000, 0x2000, mtTest);

  Intersection i2[MAX_INTERSECTIONS];
  ASSERT_EQ(collect_intersections(cache, 0x1000, 0x4000, i2), 2);
  check_intersection(i2[0], 0x1000, 0x2000, mtTest);
  check_intersection(i2[1], 0x3000, 0x4000, mtTest);
}

