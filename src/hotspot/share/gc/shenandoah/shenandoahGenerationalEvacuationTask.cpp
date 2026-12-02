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

#include "gc/shenandoah/shenandoahAsserts.hpp"
#include "gc/shenandoah/shenandoahCollectorPolicy.hpp"
#include "gc/shenandoah/shenandoahElasticTask.inline.hpp"
#include "gc/shenandoah/shenandoahGenerationalEvacuationTask.hpp"
#include "gc/shenandoah/shenandoahHeap.inline.hpp"
#include "gc/shenandoah/shenandoahInPlacePromoter.hpp"
#include "gc/shenandoah/shenandoahUtils.hpp"

class ShenandoahConcurrentEvacuator : public ObjectClosure {
private:
  ShenandoahGenerationalHeap* const _heap;
  Thread* const _thread;
public:
  explicit ShenandoahConcurrentEvacuator(ShenandoahGenerationalHeap* heap) :
          _heap(heap), _thread(Thread::current()) {}

  void do_object(oop p) override {
    shenandoah_assert_marked(nullptr, p);
    if (!ShenandoahForwarding::is_forwarded(p)) {
      _heap->evacuate_object(p, _thread);
    }
  }
};

static void maybe_log_region(const ShenandoahHeapRegion* r) {
  // This is true for every region we take action for, whether it is being evacuated or promoted in place
  assert(r->has_live(), "Region %zu should have been reclaimed early", r->index());
  LogTarget(Debug, gc) lt;
  if (lt.is_enabled()) {
    LogStream ls(lt);
    ls.print_cr("GenerationalEvacuationTask, looking at %s region %zu, (age: %d) [%s, %s, %s]",
                r->is_old()? "old": r->is_young()? "young": "free", r->index(), r->age(),
                r->is_active()? "active": "inactive",
                r->is_humongous()? (r->is_humongous_start()? "humongous_start": "humongous_continuation"): "regular",
                r->is_cset()? "cset": "not-cset");
  }
}

ShenandoahGenerationalEvacuationTask::ShenandoahGenerationalEvacuationTask(ShenandoahGenerationalHeap* heap,
                                                                           ShenandoahElasticTaskCoordinator* coordinator,
                                                                           ShenandoahCollectionSet* collection_set,
                                                                           bool only_promote_regions) :
  ShenandoahElasticMonotonicTask(heap, coordinator, "Shenandoah Evacuation"),
  _heap(heap),
  _collection_set(collection_set),
  _only_promote_regions(only_promote_regions)
{
  shenandoah_assert_generational();
  assert(_only_promote_regions == collection_set->is_empty(), "Collection set must be empty iff only promoting regions");
}

void ShenandoahGenerationalEvacuationTask::work(uint worker_id) {
  ShenandoahPhaseTimings::Phase phase = _only_promote_regions ?
    ShenandoahPhaseTimings::complete_abbreviated_promote_in_place :
    ShenandoahPhaseTimings::conc_evac;
  ShenandoahCumulativeTimingsTracker timer(phase, ShenandoahPhaseTimings::Work, worker_id);
  ShenandoahConcurrentEvacuator cl(_heap);
  ShenandoahInPlacePromoter promoter(_heap);
  bool can_evacuate = true;
  elastic_loop<true>(worker_id, [&]{
    ShenandoahHeapRegion* r = nullptr;
    if (can_evacuate && !_only_promote_regions) {
      // Take evacuation work first
      r = _collection_set->claim_next();
    }

    if (r != nullptr) {
      ShenandoahActualWorkTimingsTracker tracker(&timer);
      maybe_log_region(r);
      _heap->marked_object_iterate(r, &cl);
      if (ShenandoahCollectorPolicy::should_abandon_evacuations(r)) {
        can_evacuate = false;
      }
      return ShenandoahWorkResult::DidWork;
    }

    // No evac work left, or this thread is out of LAB space for evacuations, or we
    // are just running in place promotions
    r = _regions.next();
    if (r != nullptr) {
      ShenandoahActualWorkTimingsTracker tracker(&timer);
      if (promoter.maybe_promote_region(r)) {
        maybe_log_region(r);
      }
      return ShenandoahWorkResult::DidWork;
    }

    // Retire this thread so it stays down, even though the collection set may not be empty
    return ShenandoahWorkResult::Retire;
  });
}
