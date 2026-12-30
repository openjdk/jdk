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

#ifndef SHARE_GC_SHENANDOAH_SHENANDOAHCONTROLLER_HPP
#define SHARE_GC_SHENANDOAH_SHENANDOAHCONTROLLER_HPP

#include "gc/shared/concurrentGCThread.hpp"
#include "gc/shared/gcCause.hpp"
#include "gc/shenandoah/shenandoahAllocRequest.hpp"
#include "gc/shenandoah/shenandoahElasticTask.hpp"
#include "gc/shenandoah/shenandoahPadding.hpp"
#include "runtime/atomic.hpp"

class ShenandoahGeneration;

/**
 * This interface exposes methods necessary for the heap to interact
 * with the threads responsible for driving the collection cycle.
 */
class ShenandoahController: public ConcurrentGCThread {
public:
  enum ShenandoahCollectorPhase {
    UNSET,
    INITIALIZING,
    ROOTS,
    MARK,
    EVAC,
    UPDATE_REFS,
    PHASE_LIMIT
  };

private:
  shenandoah_padding(0);
  // A monotonically increasing GC count.
  Atomic<size_t> _gc_id;
  shenandoah_padding(1);

  // Written by control thread, read by mutators
  Atomic<ShenandoahCollectorPhase> _phase;

  // Coordinate increasing active workers during a phase
  ShenandoahElasticTaskCoordinator _coordinator;

protected:
  const Mutex::Rank WAITERS_LOCK_RANK = Mutex::safepoint - 5;
  const Mutex::Rank CONTROL_LOCK_RANK = Mutex::nosafepoint - 2;

  // This lock is used to coordinate waking up the control thread and protecting _requested_gc_cause.
  // The generational derived class also uses this lock to protect _gc_mode and _requested_generation
  Monitor _control_lock;

  // Threads waiting for a complete gc cycle (full gc or concurrent global) will wait here.
  Monitor _gc_waiters_lock;

  // Threads waiting for the gc to free memory will wait here. Note that immediate garbage may be reclaimed
  // midcycle during final mark, so we want to notify alloc waiters independently of cycle waiters. Similarly,
  // no threads should be notified when a concurrent old mark increment is interrupted.
  Monitor _alloc_waiters_lock;

  // Represents a gc request
  GCCause::Cause _requested_gc_cause;

  // The number of stalls experienced during the cycle. Incremented by mutators, reset by control thread.
  shenandoah_padding(2);
  Atomic<size_t> _alloc_stall_count;
  shenandoah_padding(3);

  // Written by control thread and mutators, clamped between ConcGCThreads and ParallelGCThreads.
  Atomic<size_t> _concurrent_workers_target;
  shenandoah_padding(4);

  // Increments the internal GC count.
  void update_gc_id();

  // Increase worker count when a stall is reported. Called from mutator thread.
  void increase_concurrent_workers_target();

  // Decrease worker count if no stalls were detected in a cycle. Called from control thread.
  void decrease_concurrent_workers_target();

  // Returns the total number of allocation stalls during a cycle
  size_t alloc_stall_count() const {
    return _alloc_stall_count.load_relaxed();
  }

  // Notify the control thread to run a cycle for the given generation
  virtual bool notify_control_thread(GCCause::Cause cause, ShenandoahGeneration* generation) = 0;

  // Notify the control thread about an allocation stall specifically. Implementation
  // will decide which generation to use and any other mode specific work that must be done.
  virtual void notify_alloc_stall(GCCause::Cause cause) = 0;

public:
  ShenandoahController();

  // Request a collection cycle. This handles "explicit" gc requests
  // like System.gc and "implicit" gc requests, like metaspace oom.
  virtual void request_gc(GCCause::Cause cause);

  // Notify threads that the gc has completed a cycle, or it's exiting.
  void notify_gc_waiters();

  // Notify threads that the gc has recovered memory, or it's exiting.
  void notify_alloc_waiters();

  // Inform the control thread that this allocation request failed. Caller will block until memory is reclaimed.
  void handle_alloc_failure(const ShenandoahAllocRequest &req);

  // Run a full GC, callers will block until at least one full GC cycle is completed.
  void handle_alloc_failure_full();

  // Return suggested number of concurrent worker threads
  size_t concurrent_workers_target() const {
    return _concurrent_workers_target.load_relaxed();
  }

  // Return the value of a monotonic increasing GC count, maintained by the control thread.
  size_t get_gc_id() const;

  ShenandoahCollectorPhase get_phase() const {
    return _phase.load_relaxed();
  }

  // Record the current phase for the cycle. Used to track where allocation stalls occur.
  void set_phase(ShenandoahCollectorPhase phase) {
    assert(ShenandoahCollectorPhase::UNSET <= phase, "Phase out of bounds: %d", phase);
    assert(phase < ShenandoahCollectorPhase::PHASE_LIMIT, "Phase out of bounds %d", phase);
    _phase.store_relaxed(phase);
  }

  ShenandoahElasticTaskCoordinator* reset_task_coordinator() {
    _coordinator.reset(this);
    return &_coordinator;
  }

  static const char* collector_phase_to_string(ShenandoahCollectorPhase phase);

protected:
  virtual void handle_requested_gc(GCCause::Cause cause);

  // Used at the end of a cycle to clear allocation failure and notify alloc waiters
  virtual void clear_allocation_failure_and_notify_waiters();
};
#endif // SHARE_GC_SHENANDOAH_SHENANDOAHCONTROLLER_HPP
