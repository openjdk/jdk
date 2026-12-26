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
 *
 */

#ifndef SHARE_GC_SHENANDOAH_SHENANDOAHPARTITIONALLOCATOR_HPP
#define SHARE_GC_SHENANDOAH_SHENANDOAHPARTITIONALLOCATOR_HPP

#include "gc/shenandoah/shenandoahAllocRequest.hpp"
#include "gc/shenandoah/shenandoahFreeSet.hpp"
#include "gc/shenandoah/shenandoahHeapRegion.hpp"
#include "memory/allocation.hpp"
#include "runtime/atomic.hpp"
#include "utilities/powerOfTwo.hpp"

// One slot of the alloc region stripe, nullptr while it awaits replenishment.
using ShenandoahAllocRegionSlot = Atomic<ShenandoahHeapRegion*>;

// Per-partition lock-free allocator. It keeps a stripe of cached "alloc regions" that threads
// bump-allocate from with CAS. When a slot is exhausted the heap-locked slow path replenishes
// it from the free set.
template<ShenandoahFreeSetPartitionId PARTITION>
class ShenandoahPartitionAllocator : public CHeapObj<mtGC> {
  friend class VMStructs;

public:
  static constexpr uint32_t MAX_ALLOC_REGIONS = 32;

private:
  ShenandoahFreeSet* const _free_set;

  // Clamp to [1, MAX_ALLOC_REGIONS] and round down to a power of 2.
  static uint32_t clamped_alloc_region_count(uint32_t alloc_region_count) {
    return round_down_power_of_2(MIN2(MAX2(alloc_region_count, 1u), MAX_ALLOC_REGIONS));
  }

  uint32_t const _alloc_region_count;       // power-of-two slot count
  uint32_t const _alloc_region_slot_mask;   // _alloc_region_count - 1

  ShenandoahAllocRegionSlot _alloc_regions[MAX_ALLOC_REGIONS];

  uint32_t alloc_region_slot(Thread* thread);

  // Scan slots for remaining capacity starting at start_slot.
  template<bool HEAP_LOCKED>
  HeapWord* try_allocate_in_alloc_regions(ShenandoahAllocRequest& req, bool& in_new_region,
                                          uint32_t start_slot, uint32_t count, uint32_t& slots_ready_to_replenish);

  bool uninstall_alloc_region(uint32_t slot, ShenandoahHeapRegion* occupant);

  HeapWord* allocate_in(ShenandoahHeapRegion* r,
                        ShenandoahAllocRequest& req,
                        bool& retired_after_alloc);

  HeapWord* try_atomic_allocate_in(ShenandoahHeapRegion* r, ShenandoahAllocRequest& req, bool& in_new_region, bool& ready_to_replenish);

  void release_alloc_region(uint32_t slot);

  // Refill the stripe on the way out of a successful allocation. Never blocks.
  void try_replenish_after_alloc();

public:
  ShenandoahPartitionAllocator(ShenandoahFreeSet* free_set, uint32_t alloc_region_count);

  uint32_t alloc_region_count() const { return _alloc_region_count; }

  HeapWord* allocate(ShenandoahAllocRequest& req, bool& in_new_region);

  // Must be called before free set rebuild (invalidates cached regions).
  void release_alloc_regions();

  // Refill empty or exhausted stripe slots from the partition in a single pass, satisfying the
  // pending request, if any, from the first reserved region that can take it. Returns the number
  // of slots filled. Caller must hold the heap lock.
  uint32_t replenish_alloc_regions(ShenandoahAllocRequest* req = nullptr,
                                   HeapWord** obj = nullptr,
                                   bool* in_new_region = nullptr);

  // Pre-fill empty stripe slots from the partition. Caller must hold heap lock.
  void reserve_alloc_regions();

  // Best-effort sum of free bytes across all cached alloc regions (relaxed reads).
  size_t remnant_bytes() const {
    const size_t min_free_bytes = ShenandoahHeap::plab_min_size() * HeapWordSize;
    size_t total = 0;
    for (uint32_t i = 0; i < _alloc_region_count; i++) {
      ShenandoahHeapRegion* r = _alloc_regions[i].load_relaxed();
      if (r != nullptr) {
        size_t free_bytes = r->free();
        if (free_bytes >= min_free_bytes) {
          total += free_bytes;
        }
      }
    }
    return total;
  }
};

#endif // SHARE_GC_SHENANDOAH_SHENANDOAHPARTITIONALLOCATOR_HPP
