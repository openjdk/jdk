/*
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
 */

#include "unittest.hpp"
#include "gc/shenandoah/shenandoahHeap.hpp"

const uint WORKERS = 16;
const double EVAC_WASTE = 1.2;
const size_t MAX_PLAB = (256 * K) / HeapWordSize;

TEST(ShenandoahGCLABSizing, worst_less_than_budget) {
  // Evac bytes = 41 MB
  // Waste = 8.2 MB
  // Budget = 4.1 MB
  // Worst = 4 MB
  bool should_start_max = ShenandoahHeap::worker_gclab_starts_at_max(41 * M, WORKERS, EVAC_WASTE, MAX_PLAB);
  EXPECT_TRUE(should_start_max);
}

TEST(ShenandoahGCLABSizing, worst_equals_budget) {
  // Evac waste is 1.5 because EVAC_WASTE - 1.0 is not exactly 0.2 in floating point.
  // We need the numbers to be exact, so that worst == budget.
  // Evac bytes = 16 MB
  // Waste = 8 MB
  // Budget = 4 MB
  // Worst = 4 MB
  bool should_start_max = ShenandoahHeap::worker_gclab_starts_at_max(16 * M, WORKERS, 1.5, MAX_PLAB);
  EXPECT_TRUE(should_start_max);
}

TEST(ShenandoahGCLABSizing, worst_greater_than_budget) {
  // Evac bytes = 39 MB
  // Waste = 7.8 MB
  // Budget = 3.9 MB
  // Worst = 4 MB
  bool should_start_max = ShenandoahHeap::worker_gclab_starts_at_max(39 * M, WORKERS, EVAC_WASTE, MAX_PLAB);
  EXPECT_FALSE(should_start_max);
}

TEST(ShenandoahGCLABSizing, no_evac_bytes) {
  // Nothing to evacuate, so workers should not initialize their GCLAB at the max.
  bool should_start_max = ShenandoahHeap::worker_gclab_starts_at_max(0, WORKERS, EVAC_WASTE, MAX_PLAB);
  EXPECT_FALSE(should_start_max);
}

TEST(ShenandoahGCLABSizing, waste_equals_zero) {
  bool should_start_max = ShenandoahHeap::worker_gclab_starts_at_max(100 * M, WORKERS, 1.0, MAX_PLAB);
  EXPECT_FALSE(should_start_max);
}
