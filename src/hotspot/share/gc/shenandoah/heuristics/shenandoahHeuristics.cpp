/*
 * Copyright (c) 2018, 2026, Red Hat, Inc. All rights reserved.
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

#include "gc/shared/gc_globals.hpp"
#include "gc/shared/gcCause.hpp"
#include "gc/shenandoah/heuristics/shenandoahHeuristics.hpp"
#include "gc/shenandoah/shenandoahAllocRate.inline.hpp"
#include "gc/shenandoah/shenandoahCollectorPolicy.hpp"
#include "gc/shenandoah/shenandoahHeap.inline.hpp"
#include "gc/shenandoah/shenandoahHeapRegion.inline.hpp"
#include "gc/shenandoah/shenandoahMarkingContext.inline.hpp"
#include "gc/shenandoah/shenandoahOldGeneration.hpp"
#include "gc/shenandoah/shenandoahTrace.hpp"
#include "gc/shenandoah/shenandoahYoungGeneration.hpp"
#include "logging/log.hpp"
#include "logging/logStream.hpp"
#include "logging/logTag.hpp"
#include "memory/resourceArea.hpp"
#include "runtime/globals.hpp"
#include "runtime/globals_extension.hpp"
#include "runtime/java.hpp"
#include "runtime/os.hpp"
#include "utilities/quickSort.hpp"

ShenandoahHeuristicsFlag::Heuristic ShenandoahHeuristicsFlag::_value = Heuristic::ADAPTIVE;
void ShenandoahHeuristicsFlag::initialize() {
  if (ShenandoahGCHeuristics == nullptr) {
    vm_exit_during_initialization("Unknown -XX:ShenandoahGCHeuristics option (null)");
  }
  if (strcmp(ShenandoahGCHeuristics, "adaptive") == 0) {
    _value = Heuristic::ADAPTIVE;
  } else if (strcmp(ShenandoahGCHeuristics, "passive") == 0) {
    _value = Heuristic::PASSIVE;
  } else if (strcmp(ShenandoahGCHeuristics, "aggressive") == 0) {
    _value = Heuristic::AGGRESSIVE;
  } else if (strcmp(ShenandoahGCHeuristics, "static") == 0) {
    warning("The 'static' heuristic has been removed, using 'adaptive'.");
    FLAG_SET_ERGO(ShenandoahGCHeuristics, "adaptive");
    _value = Heuristic::ADAPTIVE;
  } else if (strcmp(ShenandoahGCHeuristics, "compact") == 0) {
    _value = Heuristic::COMPACT;
  } else {
    vm_exit_during_initialization("Unknown -XX:ShenandoahGCHeuristics option");
  }
}

// sort by decreasing garbage (so most garbage comes first)
int ShenandoahHeuristics::compare_by_garbage(RegionData a, RegionData b) {
  if (a.get_garbage() > b.get_garbage()) {
    return -1;
  } else if (a.get_garbage() < b.get_garbage()) {
    return 1;
  } else {
    return 0;
  }
}

ShenandoahHeuristics::ShenandoahHeuristics(ShenandoahSpaceInfo* space_info) :
  _most_recent_trigger_evaluation_time(os::elapsedTime()),
  _most_recent_planned_sleep_interval(0.0),
  _start_gc_is_pending(false),
  _declined_trigger_count(0),
  _space_info(space_info),
  _region_data(nullptr),
  _guaranteed_gc_interval(0),
  _cycle_start(os::elapsedTime()),
  _last_cycle_end(0),
  _gc_times_learned(0),
  _gc_time_penalties(0),
  _bytes_used_at_end_of_gc(0)
{
  size_t num_regions = ShenandoahHeap::heap()->num_regions();
  assert(num_regions > 0, "Sanity");

  _region_data = NEW_C_HEAP_ARRAY(RegionData, num_regions, mtGC);
  for (size_t i = 0; i < num_regions; i++) {
    _region_data[i].clear();
  }
}

ShenandoahHeuristics::~ShenandoahHeuristics() {
  FREE_C_HEAP_ARRAY(_region_data);
}

void ShenandoahHeuristics::choose_collection_set(ShenandoahCollectionSet* collection_set) {
  ShenandoahHeap* heap = ShenandoahHeap::heap();

  assert(collection_set->is_empty(), "Must be empty");

  // Step 1. Build up the region candidates we care about, rejecting losers and accepting winners right away.

  size_t num_regions = heap->num_regions();

  RegionData* candidates = _region_data;

  size_t cand_idx = 0;

  size_t total_garbage = 0;

  size_t immediate_garbage = 0;
  size_t immediate_regions = 0;

  size_t free = 0;
  size_t free_regions = 0;

  for (size_t i = 0; i < num_regions; i++) {
    if (!_space_info->contains(heap->region_affiliation(i))) {
      continue;
    }

    ShenandoahHeapRegion* region = heap->get_region(i);
    size_t garbage = region->garbage();
    total_garbage += garbage;

    if (region->is_empty()) {
      free_regions++;
      free += ShenandoahHeapRegion::region_size_bytes();
    } else if (region->is_regular()) {
      if (!region->has_live()) {
        // We can recycle it right away and put it in the free set.
        immediate_regions++;
        immediate_garbage += garbage;
        region->make_trash_immediate();
      } else {
        // This is our candidate for later consideration.
        assert(region->get_top_before_promote() == nullptr,
               "Cannot add region %zu scheduled for in-place-promotion to the collection set", i);
        candidates[cand_idx].set_region_and_garbage(region, garbage);
        cand_idx++;
      }
    } else if (region->is_humongous_start()) {
      // Reclaim humongous regions here, and count them as the immediate garbage
      DEBUG_ONLY(assert_humongous_mark_consistency(region));
      if (!region->has_live()) {
        heap->trash_humongous_region_at(region);

        // Count only the start. Continuations would be counted on "trash" path
        immediate_regions++;
        immediate_garbage += garbage;
      }
    } else if (region->is_trash()) {
      // Count in just trashed humongous continuation regions
      immediate_regions++;
      immediate_garbage += garbage;
    }
  }

  // Step 2. Look back at garbage statistics, and decide if we want to collect anything,
  // given the amount of immediately reclaimable garbage. If we do, figure out the collection set.
  assert(immediate_garbage <= total_garbage,
         "Cannot have more immediate garbage than total garbage: " PROPERFMT " vs " PROPERFMT,
         PROPERFMTARGS(immediate_garbage), PROPERFMTARGS(total_garbage));

  const size_t immediate_percent = (total_garbage == 0) ? 0 : (immediate_garbage * 100 / total_garbage);

  if (immediate_percent <= ShenandoahImmediateThreshold) {
    choose_collection_set_from_regiondata(collection_set, candidates, cand_idx, immediate_garbage + free);
  } else {
    prepare_for_abbreviated_cycle();
  }

  collection_set->summarize(total_garbage, immediate_garbage, immediate_regions);
  ShenandoahTracer::report_evacuation_info(collection_set, free_regions, immediate_regions, immediate_garbage);
}

void ShenandoahHeuristics::start_idle_span() {
  // do nothing
}

void ShenandoahHeuristics::record_cycle_start() {
  _cycle_start = os::elapsedTime();
  cancel_trigger_request();
  log_debug(gc, ergo)("Declined trigger count at start: %zu", _declined_trigger_count.load_relaxed());
}

void ShenandoahHeuristics::record_cycle_end() {
  _last_cycle_end = os::elapsedTime();
  _bytes_used_at_end_of_gc = _space_info->used();

  ShenandoahHeap* heap = ShenandoahHeap::heap();
  if (!heap->mode()->is_generational()) {
    const size_t available = _space_info->soft_mutator_available();
    heap->alloc_rate().update_minimum_sample_size(available);
  }
}

bool ShenandoahHeuristics::should_start_gc() {
  if (_start_gc_is_pending.load_relaxed()) {
    log_info(gc, ergo)("GC start is already pending");
    return true;
  }
  // Perform GC to cleanup metaspace
  if (has_metaspace_oom()) {
    // Some of vmTestbase/metaspace tests depend on following line to count GC cycles
    log_trigger("%s", GCCause::to_string(GCCause::_metadata_GC_threshold));
    accept_trigger();
    return true;
  }

  if (_guaranteed_gc_interval > 0) {
    double last_time_ms = (os::elapsedTime() - _last_cycle_end) * 1000;
    if (last_time_ms > _guaranteed_gc_interval) {
      log_trigger("Guaranteed Interval. %.0f ms since last GC, above %zu ms guaranteed interval",
                  last_time_ms, _guaranteed_gc_interval);
      accept_trigger();
      return true;
    }
  }
  decline_trigger();
  return false;
}

void ShenandoahHeuristics::adjust_penalty(intx step) {
  const intx adjusted = clamp(_gc_time_penalties + step, Min_Penalty, Max_Penalty);
  if (adjusted != _gc_time_penalties) {
    _gc_time_penalties = adjusted;
    log_info(gc, ergo)("Adjusted heuristic penalty: %zd", _gc_time_penalties);
  }
}

void ShenandoahHeuristics::log_trigger(const char* fmt, ...) const {
  LogTarget(Info, gc) lt;
  if (lt.is_enabled()) {
    ResourceMark rm;
    LogStream ls(lt);
    ls.print_raw("Trigger", 7);
    if (ShenandoahHeap::heap()->mode()->is_generational()) {
      ls.print(" (%s)", _space_info->name());
    }
    ls.print_raw(": ", 2);
    va_list va;
    va_start(va, fmt);
    ls.vprint(fmt, va);
    va_end(va);
    ls.cr();
  }
}

ShenandoahHeuristics::PenaltyData ShenandoahHeuristics::consume_penalty_data() {
  const size_t declines = _declined_trigger_count.exchange(0, memory_order_relaxed);
  const bool stalls = _allocation_stalls.exchange(false, memory_order_relaxed);
  log_debug(gc, ergo)("Declined trigger count at end: %zu", declines);
  return { declines, stalls };
}

void ShenandoahHeuristics::record_concurrent_completion() {
  _gc_times_learned++;
  const PenaltyData data = consume_penalty_data();
  if (!data.stalls) {
    adjust_penalty(Concurrent_Adjust);
  } else if (data.declined_triggers > Penalty_Free_Declinations) {
    // There were stalls _and_ the trigger was lazy, penalize it.
    adjust_penalty(Stall_Penalty);
  }
}

void ShenandoahHeuristics::record_allocation_stall() {
  _allocation_stalls.store_relaxed(true);
}

void ShenandoahHeuristics::record_full_gc(GCCause::Cause cause) {
  const PenaltyData data = consume_penalty_data();
  if (cause == GCCause::_shenandoah_upgrade_to_full_gc) {
    adjust_penalty(Full_Penalty);
  } else if (data.stalls && data.declined_triggers > Penalty_Free_Declinations) {
    // There were stalls _and_ the trigger was lazy, penalize it.
    adjust_penalty(Stall_Penalty);
  }
}

void ShenandoahHeuristics::record_requested_gc() {
  // Do nothing.
}

bool ShenandoahHeuristics::can_unload_classes() {
  return ClassUnloading;
}

void ShenandoahHeuristics::initialize() {
  // Nothing to do by default.
}

void ShenandoahHeuristics::post_initialize() {
  // Nothing to do by default.
}

double ShenandoahHeuristics::elapsed_cycle_time() const {
  return os::elapsedTime() - _cycle_start;
}

#ifdef ASSERT
void ShenandoahHeuristics::assert_humongous_mark_consistency(ShenandoahHeapRegion* region) {
  assert(region->is_humongous(), "Region %zu must be humongous", region->index());
  const oop humongous_oop = cast_to_oop(region->bottom());
  ShenandoahGeneration* generation = ShenandoahHeap::heap()->generation_for(region->affiliation());
  const bool bm_live = generation->complete_marking_context()->is_marked(humongous_oop);
  const bool reg_live = region->has_live();
  assert(reg_live == bm_live,
         "Humongous liveness and marks should agree. Region live: %s; Bitmap live: %s; Region Live Words: %zu",
         BOOL_TO_STR(reg_live), BOOL_TO_STR(bm_live), region->get_live_data_words());
}
#endif

bool ShenandoahHeuristics::trigger_allocation_threshold(const size_t used, const size_t capacity) {
  if (ShenandoahAllocationThreshold == 0) {
    // Trigger is disabled
    return false;
  }

  const size_t threshold_bytes_allocated = capacity / 100 * ShenandoahAllocationThreshold;
  const size_t bytes_allocated = used > _bytes_used_at_end_of_gc ? used - _bytes_used_at_end_of_gc : 0;
  log_debug(gc, ergo)("trigger allocation threshold: used: " PROPERFMT ", soft_max_capacity: "  PROPERFMT ", "
                      "allocated_since_gc_start: "  PROPERFMT,
                      PROPERFMTARGS(used), PROPERFMTARGS(capacity), PROPERFMTARGS(bytes_allocated));

  if (bytes_allocated > threshold_bytes_allocated) {
    log_trigger("Allocation. " PROPERFMT " allocated, above " PROPERFMT " threshold",
                PROPERFMTARGS(bytes_allocated), PROPERFMTARGS(threshold_bytes_allocated));
    accept_trigger();
    return true;
  }
  return false;
}

bool ShenandoahHeuristics::trigger_min_free_threshold(const size_t available, const size_t capacity) {
  const size_t min_threshold = capacity / 100 * ShenandoahMinFreeThreshold;
  log_debug(gc, ergo)("trigger min free threshold: available: " PROPERFMT ", soft_max_capacity: "  PROPERFMT,
                      PROPERFMTARGS(available), PROPERFMTARGS(capacity));

  if (available < min_threshold) {
    log_trigger("Occupancy. " PROPERFMT " free, below " PROPERFMT " threshold",
                PROPERFMTARGS(available), PROPERFMTARGS(min_threshold));
    accept_trigger();
    return true;
  }
  return false;
}
