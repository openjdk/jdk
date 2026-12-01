/*
 * Copyright Amazon.com Inc. or its affiliates. All Rights Reserved.
 * Copyright (c) 2025, 2026, Oracle and/or its affiliates. All rights reserved.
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

#ifndef SHARE_GC_SHENANDOAH_SHENANDOAHFREESET_INLINE_HPP
#define SHARE_GC_SHENANDOAH_SHENANDOAHFREESET_INLINE_HPP

#include "gc/shenandoah/shenandoahFreeSet.hpp"

#include "gc/shenandoah/shenandoahAffiliation.hpp"
#include "gc/shenandoah/shenandoahHeap.inline.hpp"
#include "gc/shenandoah/shenandoahHeapRegion.inline.hpp"
#include "gc/shenandoah/shenandoahOldGeneration.hpp"
#include "gc/shenandoah/shenandoahSimpleBitMap.inline.hpp"

class ShenandoahLeftRightIterator {
private:
  idx_t _idx;
  idx_t _end;
  ShenandoahRegionPartitions* _partitions;
  ShenandoahFreeSetPartitionId _partition;
public:
  explicit ShenandoahLeftRightIterator(ShenandoahRegionPartitions* partitions,
                                       ShenandoahFreeSetPartitionId partition, bool use_empty = false)
    : _idx(0), _end(0), _partitions(partitions), _partition(partition) {
    _idx = use_empty ? _partitions->leftmost_empty(_partition) : _partitions->leftmost(_partition);
    _end = use_empty ? _partitions->rightmost_empty(_partition) : _partitions->rightmost(_partition);
  }

  bool has_next() const {
    if (_idx <= _end) {
      assert(_partitions->in_free_set(_partition, _idx), "Boundaries or find_last_set_bit failed: %zd", _idx);
      return true;
    }
    return false;
  }

  idx_t current() const {
    return _idx;
  }

  idx_t next() {
    _idx = _partitions->find_index_of_next_available_region(_partition, _idx + 1);
    return current();
  }
};

class ShenandoahRightLeftIterator {
private:
  idx_t _idx;
  idx_t _end;
  ShenandoahRegionPartitions* _partitions;
  ShenandoahFreeSetPartitionId _partition;
public:
  explicit ShenandoahRightLeftIterator(ShenandoahRegionPartitions* partitions,
                                       ShenandoahFreeSetPartitionId partition, bool use_empty = false)
    : _idx(0), _end(0), _partitions(partitions), _partition(partition) {
    _idx = use_empty ? _partitions->rightmost_empty(_partition) : _partitions->rightmost(_partition);
    _end = use_empty ? _partitions->leftmost_empty(_partition) : _partitions->leftmost(_partition);
  }

  bool has_next() const {
    if (_idx >= _end) {
      assert(_partitions->in_free_set(_partition, _idx), "Boundaries or find_last_set_bit failed: %zd", _idx);
      return true;
    }
    return false;
  }

  idx_t current() const {
    return _idx;
  }

  idx_t next() {
    _idx = _partitions->find_index_of_previous_available_region(_partition, _idx - 1);
    return current();
  }
};

template<ShenandoahFreeSetPartitionId PARTITION, typename NextSlotFn, typename InstallFn>
void ShenandoahFreeSet::reserve_alloc_regions(size_t min_free_words, NextSlotFn next_slot, InstallFn install) {
  shenandoah_assert_heaplocked();
  if constexpr (PARTITION == ShenandoahFreeSetPartitionId::Mutator) {
    update_allocation_bias();
  }
  if (_partitions.is_empty(PARTITION)) {
    return;
  }

  constexpr ShenandoahAffiliation affiliation =
    (PARTITION == ShenandoahFreeSetPartitionId::OldCollector) ? OLD_GENERATION : YOUNG_GENERATION;
  const size_t min_free_bytes = min_free_words * HeapWordSize;

  uint32_t reserved_count = 0;
  // Number of empty regions consumed from PARTITION; the empty-region count is adjusted once below.
  size_t emptied_regions = 0;

  auto reserve_from = [&](auto& iterator) {
    auto slot = next_slot();
    for (idx_t idx = iterator.current(); slot != nullptr && iterator.has_next(); idx = iterator.next()) {
      ShenandoahHeapRegion* r = _heap->get_region(idx);
      if (_heap->is_concurrent_weak_root_in_progress() && r->is_trash()) {
        continue;
      }
      r->try_recycle_under_lock();
      assert(r->is_affiliated() || r->is_empty(), "Affiliated or empty");
      // Collectors only take an affiliated region matching their generation, or an empty region.
      if (!r->is_empty() && r->affiliation() != affiliation) {
        continue;
      }
      if (alloc_capacity(r) < min_free_bytes) {
        continue;
      }
      // Empty count is availability-based, not state-based; decrement independently of is_empty() below.
      if (alloc_capacity(r) == _partitions.region_size_bytes()) {
        emptied_regions++;
      }
      if (r->is_empty()) {
        assert(r->affiliation() == FREE, "Empty region must be free");
        r->set_affiliation(affiliation);
        r->make_regular_allocation(affiliation);
        if constexpr (PARTITION == ShenandoahFreeSetPartitionId::OldCollector) {
          r->end_preemptible_coalesce_and_fill();
          _heap->old_generation()->clear_cards_for(r);
        }
      }
      // Retire from the partition now; defer the partition-total recompute to the batch end.
      _partitions.retire_from_partition(PARTITION, idx, r->used());
      // Activate before assert_bounds().
      r->set_active_alloc_region(PARTITION != ShenandoahFreeSetPartitionId::Mutator);
      install(slot, r);
      reserved_count++;
      slot = next_slot();
    }
  };

  if (_partitions.alloc_from_left_bias(PARTITION)) {
    ShenandoahLeftRightIterator iterator(&_partitions, PARTITION);
    reserve_from(iterator);
  } else {
    ShenandoahRightLeftIterator iterator(&_partitions, PARTITION);
    reserve_from(iterator);
  }

  // Reconcile the deferred per-region retires with a single recompute.
  if (reserved_count > 0 || emptied_regions > 0) {
    if (emptied_regions > 0) {
      _partitions.decrease_empty_region_counts(PARTITION, emptied_regions);
    }
    if constexpr (PARTITION == ShenandoahFreeSetPartitionId::Mutator) {
      recompute_total_used</* Mutator */ true, /* Collector */ false, /* OldCollector */ false>();
      recompute_total_affiliated</* MutatorEmptiesChanged */ true, /* CollectorEmptiesChanged */ false,
                                 /* OldCollectorEmptiesChanged */ false, /* MutatorSizeChanged */ false,
                                 /* CollectorSizeChanged */ false, /* OldCollectorSizeChanged */ false,
                                 /* AffiliatedChangesAreYoungNeutral */ false, /* AffiliatedChangesAreGlobalNeutral */ false,
                                 /* UnaffiliatedChangesAreYoungNeutral */ false>();
    } else if constexpr (PARTITION == ShenandoahFreeSetPartitionId::Collector) {
      recompute_total_used</* Mutator */ false, /* Collector */ true, /* OldCollector */ false>();
      recompute_total_affiliated</* MutatorEmptiesChanged */ false, /* CollectorEmptiesChanged */ true,
                                 /* OldCollectorEmptiesChanged */ false, /* MutatorSizeChanged */ false,
                                 /* CollectorSizeChanged */ false, /* OldCollectorSizeChanged */ false,
                                 /* AffiliatedChangesAreYoungNeutral */ false, /* AffiliatedChangesAreGlobalNeutral */ false,
                                 /* UnaffiliatedChangesAreYoungNeutral */ false>();
    } else {
      recompute_total_used</* Mutator */ false, /* Collector */ false, /* OldCollector */ true>();
      recompute_total_affiliated</* MutatorEmptiesChanged */ false, /* CollectorEmptiesChanged */ false,
                                 /* OldCollectorEmptiesChanged */ true, /* MutatorSizeChanged */ false,
                                 /* CollectorSizeChanged */ false, /* OldCollectorSizeChanged */ false,
                                 /* AffiliatedChangesAreYoungNeutral */ true, /* AffiliatedChangesAreGlobalNeutral */ false,
                                 /* UnaffiliatedChangesAreYoungNeutral */ true>();
    }
    _partitions.assert_bounds();
  }
}

#endif // SHARE_GC_SHENANDOAH_SHENANDOAHFREESET_INLINE_HPP
