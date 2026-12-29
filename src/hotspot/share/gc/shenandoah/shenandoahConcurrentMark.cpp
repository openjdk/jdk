/*
 * Copyright (c) 2013, 2021, Red Hat, Inc. All rights reserved.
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


#include "gc/shared/satbMarkQueue.hpp"
#include "gc/shenandoah/shenandoahBarrierSet.inline.hpp"
#include "gc/shenandoah/shenandoahClosures.inline.hpp"
#include "gc/shenandoah/shenandoahConcurrentMark.hpp"
#include "gc/shenandoah/shenandoahElasticTask.hpp"
#include "gc/shenandoah/shenandoahGeneration.hpp"
#include "gc/shenandoah/shenandoahHeap.inline.hpp"
#include "gc/shenandoah/shenandoahMark.inline.hpp"
#include "gc/shenandoah/shenandoahPhaseTimings.hpp"
#include "gc/shenandoah/shenandoahReferenceProcessor.hpp"
#include "gc/shenandoah/shenandoahRootProcessor.inline.hpp"
#include "gc/shenandoah/shenandoahScanRemembered.inline.hpp"
#include "gc/shenandoah/shenandoahTaskqueue.inline.hpp"
#include "gc/shenandoah/shenandoahUtils.hpp"
#include "memory/iterator.inline.hpp"
#include "memory/resourceArea.hpp"
#include "runtime/continuation.hpp"
#include "runtime/threads.hpp"

template <ShenandoahGenerationType GENERATION>
class ShenandoahConcurrentMarkingTask : public WorkerTask {
  ShenandoahElasticTaskCoordinator* const _coordinator;
  ShenandoahConcurrentMark* const _cm;
  ShenandoahTaskTerminator* const _terminator;

public:
  ShenandoahConcurrentMarkingTask(ShenandoahElasticTaskCoordinator* coordinator, ShenandoahConcurrentMark* cm, ShenandoahTaskTerminator* terminator)
    : WorkerTask("Shenandoah Concurrent Mark")
    , _coordinator(coordinator), _cm(cm), _terminator(terminator) {
  }

  void work(uint worker_id) override {
    const auto admission_result = _coordinator->wait_for_admission();
    if (admission_result == ShenandoahElasticTaskCoordinator::Dismissed) {
      return;
    }

    bool joined = true;
    if (admission_result == ShenandoahElasticTaskCoordinator::Late) {
      joined = _terminator->try_join();
    }

    if (joined) {
      ShenandoahConcurrentWorkerSession worker_session(worker_id);
      SuspendibleThreadSetJoiner stsj(true);
      ShenandoahWorkerTimingsTracker timer(ShenandoahPhaseTimings::conc_mark, ShenandoahPhaseTimings::Work, worker_id, true);
      _cm->mark_loop<GENERATION, /* cancellable = */ true>(worker_id, _terminator);
    }

    // Even if this thread did not join the workers, tell the coordinator it completed
    _coordinator->complete();
  }
};

template <ShenandoahGenerationType GENERATION>
class ShenandoahFinalMarkingTask : public WorkerTask {
private:
  ShenandoahConcurrentMark* _cm;
  ShenandoahTaskTerminator* _terminator;

public:
  ShenandoahFinalMarkingTask(ShenandoahConcurrentMark* cm, ShenandoahTaskTerminator* terminator) :
    WorkerTask("Shenandoah Final Mark"), _cm(cm), _terminator(terminator) {}

  void work(uint worker_id) {
    ShenandoahWorkerTimingsTracker timer(ShenandoahPhaseTimings::finish_mark, ShenandoahPhaseTimings::Work, worker_id, true);
    ShenandoahParallelWorkerSession worker_session(worker_id);
    _cm->mark_loop<GENERATION, /* cancellable = */ false>(worker_id, _terminator);
    assert(_cm->task_queues()->is_empty(), "Should be empty");
  }
};

ShenandoahConcurrentMark::ShenandoahConcurrentMark(ShenandoahGeneration* generation, bool bootstrapping) :
  ShenandoahMark(generation, bootstrapping) {}

// Mark concurrent roots during concurrent phases
template <ShenandoahGenerationType GENERATION>
class ShenandoahMarkConcurrentRootsTask : public WorkerTask {
private:
  SuspendibleThreadSetJoiner          _sts_joiner;
  ShenandoahConcurrentRootScanner     _root_scanner;
  ShenandoahTaskQueueSet* const  _queue_set;
  ShenandoahTaskQueueSet* const  _old_queue_set;
  ShenandoahReferenceProcessor* const _rp;

public:
  ShenandoahMarkConcurrentRootsTask(ShenandoahTaskQueueSet* qs,
                                    ShenandoahTaskQueueSet* old,
                                    ShenandoahReferenceProcessor* rp,
                                    ShenandoahPhaseTimings::Phase phase,
                                    uint nworkers);
  void work(uint worker_id);
};

template <ShenandoahGenerationType GENERATION>
ShenandoahMarkConcurrentRootsTask<GENERATION>::ShenandoahMarkConcurrentRootsTask(ShenandoahTaskQueueSet* qs,
                                                                                 ShenandoahTaskQueueSet* old,
                                                                                 ShenandoahReferenceProcessor* rp,
                                                                                 ShenandoahPhaseTimings::Phase phase,
                                                                                 uint nworkers) :
  WorkerTask("Shenandoah Concurrent Mark Roots"),
  _root_scanner(nworkers, phase),
  _queue_set(qs),
  _old_queue_set(old),
  _rp(rp) {
  _queue_set->resize(nworkers);
  if (_old_queue_set != nullptr) {
    _old_queue_set->resize(nworkers);
  }
  assert(!ShenandoahHeap::heap()->has_forwarded_objects(), "Not expected");
}

template <ShenandoahGenerationType GENERATION>
void ShenandoahMarkConcurrentRootsTask<GENERATION>::work(uint worker_id) {
  ShenandoahConcurrentWorkerSession worker_session(worker_id);
  ShenandoahTaskQueue* q = _queue_set->queue(worker_id);
  ShenandoahTaskQueue* old_q = (_old_queue_set == nullptr) ? nullptr : _old_queue_set->queue(worker_id);
  ShenandoahMarkRefsClosure<GENERATION> cl(q, _rp, old_q);
  _root_scanner.roots_do(&cl, worker_id);
}

void ShenandoahConcurrentMark::mark_concurrent_roots() {
  ShenandoahHeap* const heap = ShenandoahHeap::heap();
  assert(!heap->has_forwarded_objects(), "Not expected");

  WorkerThreads* workers = heap->workers();
  ShenandoahReferenceProcessor* rp = _generation->ref_processor();

  switch (_generation->type()) {
    case YOUNG: {
      auto old_queues = _bootstrapping ? old_task_queues() : nullptr;
      ShenandoahMarkConcurrentRootsTask<YOUNG> task(task_queues(), old_queues, rp,
                                                    ShenandoahPhaseTimings::conc_mark_roots, workers->active_workers());
      workers->run_task(&task);
      break;
    }
    case GLOBAL: {
      assert(old_task_queues() == nullptr, "Global mark should not have old gen mark queues");
      ShenandoahMarkConcurrentRootsTask<GLOBAL> task(task_queues(), nullptr, rp,
                                                     ShenandoahPhaseTimings::conc_mark_roots, workers->active_workers());
      workers->run_task(&task);
      break;
    }
    case NON_GEN: {
      assert(old_task_queues() == nullptr, "Non-generational mark should not have old gen mark queues");
      ShenandoahMarkConcurrentRootsTask<NON_GEN> task(task_queues(), nullptr, rp,
                                                      ShenandoahPhaseTimings::conc_mark_roots, workers->active_workers());
      workers->run_task(&task);
      break;
    }
    case OLD: {
      // We use a YOUNG generation cycle to bootstrap concurrent old marking.
      ShouldNotReachHere();
      break;
    }
    default:
      ShouldNotReachHere();
  }
}

void ShenandoahConcurrentMark::concurrent_mark() {
  ShenandoahHeap* const heap = ShenandoahHeap::heap();
  WorkerThreads* workers = heap->workers();
  uint nworkers = workers->max_workers();
  task_queues()->resize(nworkers);
  if (old_task_queues() != nullptr) {
    old_task_queues()->resize(nworkers);
  }

  ShenandoahGenerationType gen_type = _generation->type();
  if (gen_type == YOUNG) {
    _remembered_set_scanner.reset();
  }

  ShenandoahSATBMarkQueueSet& qset = ShenandoahBarrierSet::satb_mark_queue_set();
  ShenandoahFlushSATBHandshakeClosure flush_satb(qset);
  for (uint flushes = 0; flushes < ShenandoahMaxSATBBufferFlushes; flushes++) {
    ShenandoahElasticTaskCoordinator* coordinator = heap->control_thread()->reset_task_coordinator();
    ShenandoahTaskTerminator terminator(coordinator->initial(), task_queues());
    switch (gen_type) {
      case YOUNG: {
        ShenandoahConcurrentMarkingTask<YOUNG> task(coordinator, this, &terminator);
        workers->run_task(&task);
        break;
      }
      case OLD: {
        ShenandoahConcurrentMarkingTask<OLD> task(coordinator, this, &terminator);
        workers->run_task(&task);
        break;
      }
      case GLOBAL: {
        ShenandoahConcurrentMarkingTask<GLOBAL> task(coordinator, this, &terminator);
        workers->run_task(&task);
        break;
      }
      case NON_GEN: {
        ShenandoahConcurrentMarkingTask<NON_GEN> task(coordinator, this, &terminator);
        workers->run_task(&task);
        break;
      }
      default:
        ShouldNotReachHere();
    }

    if (heap->cancelled_gc()) {
      // GC is cancelled, break out.
      break;
    }

    {
      ShenandoahTimingsTracker t(ShenandoahPhaseTimings::conc_mark_satb_flush, true);
      Handshake::execute(&flush_satb);
      workers->threads_do(&flush_satb);
    }

    if (qset.completed_buffers_num() == 0) {
      // No complete SATB buffers after the flush, break out.
      break;
    }
  }

  if (gen_type == YOUNG && ShenandoahEnableCardStats) {
    ShenandoahScanRemembered* scanner = heap->old_generation()->card_scan();
    assert(scanner != nullptr, "Not generational");
    scanner->log_card_stats(nworkers, CARD_STAT_SCAN_RS);
  }

  assert(task_queues()->is_empty() || heap->cancelled_gc(), "Should be empty when not cancelled");
}

void ShenandoahConcurrentMark::finish_mark() {
  assert(ShenandoahSafepoint::is_at_shenandoah_safepoint(), "Must be at a safepoint");
  assert(Thread::current()->is_VM_thread(), "Must by VM Thread");
  finish_mark_work();
  assert(task_queues()->is_empty(), "Should be empty");
  assert(!_generation->is_young() || !_remembered_set_scanner.has_next(), "Remembered set scan has chunks remaining.");

  _generation->set_concurrent_mark_in_progress(false);
  _generation->set_mark_complete();

  end_mark();
}

void ShenandoahConcurrentMark::finish_mark_work() {
  ShenandoahHeap* const heap = ShenandoahHeap::heap();
  SATBMarkQueueSet& satb_mq_set = ShenandoahBarrierSet::satb_mark_queue_set();

  // First drain all remaining SATB buffers and put them to SATB MQ.
  // Also, while we are iterating threads, mark the invisible roots.
  {
    ShenandoahTimingsTracker t(ShenandoahPhaseTimings::final_mark_flush_satb_roots);
    ShenandoahInvisibleRootsMarkClosure invisible_cl;
    ShenandoahFlushSATB flush_cl(satb_mq_set);
    ShenandoahMultiThreadClosure mux(flush_cl, invisible_cl);
    Threads::threads_do(&mux);
  }

  // There is a very high chance we have already completed the marking.
  // But if there is outstanding work, finish it now.
  if (!task_queues()->is_empty() || satb_mq_set.completed_buffers_num() > 0) {
    ShenandoahGCPhase phase(ShenandoahPhaseTimings::finish_mark);

    uint nworkers = heap->workers()->active_workers();
    task_queues()->resize(nworkers);
    if (old_task_queues() != nullptr) {
      old_task_queues()->resize(nworkers);
    }
    ShenandoahTaskTerminator terminator(nworkers, task_queues());

    switch (_generation->type()) {
      case YOUNG:{
        ShenandoahFinalMarkingTask<YOUNG> task(this, &terminator);
        heap->workers()->run_task(&task);
        break;
      }
      case OLD:{
        ShenandoahFinalMarkingTask<OLD> task(this, &terminator);
        heap->workers()->run_task(&task);
        break;
      }
      case GLOBAL:{
        ShenandoahFinalMarkingTask<GLOBAL> task(this, &terminator);
        heap->workers()->run_task(&task);
        break;
      }
      case NON_GEN:{
        ShenandoahFinalMarkingTask<NON_GEN> task(this, &terminator);
        heap->workers()->run_task(&task);
        break;
      }
      default:
        ShouldNotReachHere();
    }
  }

  assert(task_queues()->is_empty(), "Should be empty");
  assert(satb_mq_set.completed_buffers_num() == 0, "Should be empty");
}
