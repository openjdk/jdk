/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
 * Copyright Amazon.com Inc. or its affiliates. All Rights Reserved.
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

#include "cds/aotMappedHeapWriter.hpp"
#include "cds/archiveUtils.hpp"
#include "unittest.hpp"

#if INCLUDE_CDS_JAVA_HEAP

class HeapRootSegmentsTest {
public:
  constexpr static int MIN_GC_REGION_ALIGNMENT = AOTMappedHeapWriter::MIN_GC_REGION_ALIGNMENT;

  static HeapRootSegments make_segments(int roots_count) {
    return HeapRootSegments(roots_count, MIN_GC_REGION_ALIGNMENT, min_filler_bytes());
  }

  // If there is a gap to be filled at the end of an AOT heap region, the gap must be at least this
  // number of bytes.
  static size_t min_filler_bytes() {
    return AOTMappedHeapWriter::filler_array_byte_size(0);
  }

  // Number of elements in the largest possible segment
  static int max_size_in_elems() {
    HeapRootSegments dummy = make_segments(100);
    return dummy.max_size_in_elems();
  }
};

// HeapRootSegments may add a few dummy roots for alignment purposes. This depends
// on objArrayOop layout, but should never be more than 10 regardless of VM build
// and runtime options.
constexpr int MAX_DUMMY_ROOTS = 10;

TEST_VM(HeapRootSegmentsTest, basic) {
  int num_roots = 10;
  HeapRootSegments seg = HeapRootSegmentsTest::make_segments(num_roots);
  ASSERT_EQ(seg.count(), size_t(1));
  ASSERT_GE(seg.size_in_elems(0), num_roots); // Dummies may be added
  ASSERT_LT(seg.size_in_elems(0), num_roots + MAX_DUMMY_ROOTS); // Don't add too many dummies
}

TEST_VM(HeapRootSegmentsTest, last_segment_is_full) {
  int max_elems = HeapRootSegmentsTest::max_size_in_elems();

  HeapRootSegments seg1 = HeapRootSegmentsTest::make_segments(max_elems);
  ASSERT_EQ(seg1.count(), size_t(1));
  ASSERT_EQ(seg1.size_in_elems(0), max_elems);

  HeapRootSegments seg2 = HeapRootSegmentsTest::make_segments(max_elems * 2);
  ASSERT_EQ(seg2.count(), size_t(2));
  ASSERT_EQ(seg2.size_in_elems(0), max_elems);
  ASSERT_EQ(seg2.size_in_elems(1), max_elems);
}

TEST_VM(HeapRootSegmentsTest, gap_sizes) {
  int max_elems = HeapRootSegmentsTest::max_size_in_elems();
  size_t heap_region_size = HeapRootSegmentsTest::MIN_GC_REGION_ALIGNMENT;

  // Test gap handling for all cases up to 3 segments.
  for (int num_roots = 1; num_roots <= max_elems * 3; num_roots++) {
    HeapRootSegments seg = HeapRootSegmentsTest::make_segments(num_roots);

    // We may add a few dummy roots for alignment
    ASSERT_GE(seg.roots_count(), num_roots);
    ASSERT_LT(seg.roots_count(), num_roots + MAX_DUMMY_ROOTS); // Don't add too many dummies

    // Shouldn't add too many dummies that would add an extra segment
    ASSERT_EQ(seg.count(), size_t((num_roots + max_elems - 1) / max_elems));

    for (size_t i = 0; i < seg.count(); i++) {
      size_t segment_byte_size = seg.size_in_bytes(i);
      ASSERT_GE(heap_region_size, segment_byte_size);
      if (i < seg.count() - 1) {
        // Only last segment can have a gap
        ASSERT_EQ(heap_region_size, segment_byte_size);
      } else {
        size_t remainder = heap_region_size - segment_byte_size;
        if (remainder != 0) {
          // If we have a gap, it must be at least min_filler_bytes
          ASSERT_GE(remainder, HeapRootSegmentsTest::min_filler_bytes());
        }
      }
    }
  }
}

#endif // INCLUDE_CDS_JAVA_HEAP
