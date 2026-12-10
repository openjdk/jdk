/*
 * Copyright (c) 2018, 2026, Red Hat, Inc. All rights reserved.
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

#ifndef SHARE_GC_SHENANDOAH_HEURISTICS_SHENANDOAHHEURISTICS_HPP
#define SHARE_GC_SHENANDOAH_HEURISTICS_SHENANDOAHHEURISTICS_HPP

#include "gc/shared/gcCause.hpp"
#include "gc/shenandoah/heuristics/shenandoahSpaceInfo.hpp"
#include "gc/shenandoah/shenandoahPadding.hpp"
#include "gc/shenandoah/shenandoahSharedVariables.hpp"
#include "memory/allocation.hpp"
#include "memory/allStatic.hpp"
#include "nmt/memTag.hpp"
#include "runtime/atomic.hpp"
#include "runtime/atomicAccess.hpp"
#include "runtime/globals_extension.hpp"
#include "utilities/debug.hpp"
#include "utilities/globalDefinitions.hpp"
#include "utilities/macros.hpp"

#define SHENANDOAH_ERGO_DISABLE_FLAG(name)                                  \
  do {                                                                      \
    if (FLAG_IS_DEFAULT(name) && (name)) {                                  \
      log_info(gc)("Heuristics ergonomically sets -XX:-" #name);            \
      FLAG_SET_ERGO(name, false);                                           \
    }                                                                       \
  } while (0)

#define SHENANDOAH_ERGO_ENABLE_FLAG(name)                                   \
  do {                                                                      \
    if (FLAG_IS_DEFAULT(name) && !(name)) {                                 \
      log_info(gc)("Heuristics ergonomically sets -XX:+" #name);            \
      FLAG_SET_ERGO(name, true);                                            \
    }                                                                       \
  } while (0)

#define SHENANDOAH_ERGO_OVERRIDE_DEFAULT(name, value)                       \
  do {                                                                      \
    if (FLAG_IS_DEFAULT(name)) {                                            \
      log_info(gc)("Heuristics ergonomically sets -XX:" #name "=" #value);  \
      FLAG_SET_ERGO(name, value);                                           \
    }                                                                       \
  } while (0)

class ShenandoahCollectionSet;
class ShenandoahHeap;
class ShenandoahHeapRegion;

class ShenandoahHeuristicsFlag : public AllStatic {
public:
  enum class Heuristic {
    ADAPTIVE, PASSIVE, AGGRESSIVE, COMPACT
  };

  static void initialize();
  static Heuristic value() {
    return _value;
  }
private:
  static Heuristic _value;
};

/*
 * Shenandoah heuristics are primarily responsible for deciding when to start
 * a collection cycle and choosing which regions will be evacuated during the
 * cycle.
 */
class ShenandoahHeuristics : public CHeapObj<mtGC> {
  static constexpr intx Concurrent_Adjust   = -1; // recover from penalties
  static constexpr intx Stall_Penalty       = 10; // how much to penalize average GC duration history on allocation stall
  static constexpr intx Full_Penalty        = 20; // how much to penalize average GC duration history on Full GC
  static constexpr intx Min_Penalty         = 0;
  static constexpr intx Max_Penalty         = 100;

  // How many times can I decline a trigger opportunity without being penalized for excessive idle span before trigger?
  static constexpr size_t Penalty_Free_Declinations = 16;

#ifdef ASSERT
  enum UnionTag {
    is_uninitialized, is_garbage, is_live_data
  };
#endif

  double _most_recent_trigger_evaluation_time;
  double _most_recent_planned_sleep_interval;

protected:
  static constexpr uint Moving_Average_Samples = 10; // Number of samples to store in moving averages

  // True denotes that GC has been triggered, so no need to trigger again.
  shenandoah_padding(0);
  Atomic<bool> _start_gc_is_pending;

  // This counts how many times since previous GC finished that this heuristic has answered false to should_start_gc().
  // If allocations stall during a concurrent gc and this is above Penalty_Free_Declinations at the end of the cycle,
  // the heuristics will be 'penalized' in a way that will make them start the next concurrent cycle sooner. Also
  // note that once the trigger has been accepted, _start_gc_is_pending will be set and subsequent attempts to evaluate
  // the trigger conditions will return early and will not increase _declined_trigger_count. This is written to
  // by both the regulator and control thread, read by control thread.
  shenandoah_padding(1);
  Atomic<size_t> _declined_trigger_count;
  shenandoah_padding(2);
  Atomic<bool> _allocation_stalls;
  shenandoah_padding(3);

  // Snapshot declined trigger count and alloc stalls to compute appropriate penalties (if warranted)
  struct PenaltyData {
    size_t declined_triggers;
    bool stalls;
  };

  class RegionData {
    private:
    ShenandoahHeapRegion* _region;
    union {
      size_t _garbage;          // Not used by old-gen heuristics.
      size_t _live_data;        // Only used for old-gen heuristics, which prioritizes retention of _live_data over garbage reclaim
    } _region_union;
#ifdef ASSERT
    UnionTag _union_tag;
#endif

    public:

    void clear() {
      _region = nullptr;
      _region_union._garbage = 0;
#ifdef ASSERT
      _union_tag = is_uninitialized;
#endif
    }

    void set_region_and_garbage(ShenandoahHeapRegion* region, size_t garbage) {
      _region = region;
      _region_union._garbage = garbage;
#ifdef ASSERT
      _union_tag = is_garbage;
#endif
    }

    void set_region_and_livedata(ShenandoahHeapRegion* region, size_t live) {
      _region = region;
      _region_union._live_data = live;
#ifdef ASSERT
      _union_tag = is_live_data;
#endif
    }

    void update_livedata(size_t live) {
      _region_union._live_data = live;
#ifdef ASSERT
      _union_tag = is_live_data;
#endif
    }

    ShenandoahHeapRegion* get_region() const {
      assert(_union_tag != is_uninitialized, "Cannot fetch region from uninitialized RegionData");
      return _region;
    }

    size_t get_garbage() const {
      assert(_union_tag == is_garbage, "Invalid union fetch");
      return _region_union._garbage;
    }

    size_t get_livedata() const {
      assert(_union_tag == is_live_data, "Invalid union fetch");
      return _region_union._live_data;
    }
  };

  // Source of information about the memory space managed by this heuristic
  ShenandoahSpaceInfo* _space_info;

  // Depending on generation mode, region data represents the results of the relevant
  // most recently completed marking pass:
  //   - in GLOBAL mode, global marking pass
  //   - in OLD mode,    old-gen marking pass
  //   - in YOUNG mode,  young-gen marking pass
  //
  // Note that there is some redundancy represented in region data because
  // each instance is an array large enough to hold all regions. However,
  // any region in young-gen is not in old-gen. And any time we are
  // making use of the GLOBAL data, there is no need to maintain the
  // YOUNG or OLD data. Consider this redundancy of data structure to
  // have negligible cost unless proven otherwise.
  RegionData* _region_data;

  size_t _guaranteed_gc_interval;

  double _cycle_start;
  double _last_cycle_end;

  size_t _gc_times_learned;
  intx _gc_time_penalties;

  // There may be many threads that contend to set this flag
  ShenandoahSharedFlag _metaspace_oom;

  static int compare_by_garbage(RegionData a, RegionData b);

  // This is a helper function to choose_collection_set()
  virtual void choose_collection_set_from_regiondata(ShenandoahCollectionSet* set,
                                                     RegionData* data, size_t data_size,
                                                     size_t free) = 0;

  // Called when immediate garbage threshold is reached.
  virtual void prepare_for_abbreviated_cycle() {}

  virtual void adjust_penalty(intx step);

  void decline_trigger() {
    _declined_trigger_count.add_then_fetch(1UL, memory_order_relaxed);
  }

  double get_most_recent_wake_time() const {
    return _most_recent_trigger_evaluation_time;
  }

  double get_planned_sleep_interval() const {
    return _most_recent_planned_sleep_interval;
  }

public:
  ShenandoahHeuristics(ShenandoahSpaceInfo* space_info);
  virtual ~ShenandoahHeuristics();

  void record_metaspace_oom()     { _metaspace_oom.set(); }
  void clear_metaspace_oom()      { _metaspace_oom.unset(); }
  bool has_metaspace_oom() const  { return _metaspace_oom.is_set(); }

  void set_guaranteed_gc_interval(size_t guaranteed_gc_interval) {
    _guaranteed_gc_interval = guaranteed_gc_interval;
  }

  virtual void start_idle_span();
  virtual void compute_headroom_adjustment() {
    // Default implementation does nothing.
  }

  double cycle_start_time_seconds() const {
    return _cycle_start;
  }

  virtual void record_cycle_start();
  virtual void record_cycle_end();

  void update_should_start_query_times(double now, double planned_sleep_interval) {
    _most_recent_trigger_evaluation_time = now;
    _most_recent_planned_sleep_interval = planned_sleep_interval;
  }

  void accept_trigger() {
    _start_gc_is_pending.store_relaxed(true);
  }

  void cancel_trigger_request() {
    _start_gc_is_pending.store_relaxed(false);
  }

  virtual bool should_start_gc();

  virtual void record_concurrent_completion();

  virtual void record_full_gc(GCCause::Cause cause);

  virtual void record_requested_gc();

  virtual void record_allocation_stall();

  // Choose the collection set, returning the number of regions that need to be transferred to the old reserve from the young
  // reserve in order to effectively evacuate the chosen collection set.  In non-generational mode, the return value is 0.
  virtual void choose_collection_set(ShenandoahCollectionSet* collection_set);

  virtual bool can_unload_classes();

  virtual void initialize();
  virtual void post_initialize();

  double elapsed_cycle_time() const;

  // Format prefix and emit log message indicating a GC cycle hs been triggered
  void log_trigger(const char* fmt, ...) const ATTRIBUTE_PRINTF(2, 3);

  // Trigger when bytes allocated since last gc cycle exceeds threshold
  bool trigger_allocation_threshold(size_t used, size_t capacity);

  // Trigger when bytes available falls below min free threshold
  bool trigger_min_free_threshold(size_t available, size_t capacity);

  PenaltyData consume_penalty_data();

  DEBUG_ONLY(static void assert_humongous_mark_consistency(ShenandoahHeapRegion* region));

private:
  // for allocation threshold trigger
  size_t _bytes_used_at_end_of_gc;
};

#endif // SHARE_GC_SHENANDOAH_HEURISTICS_SHENANDOAHHEURISTICS_HPP
