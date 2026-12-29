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

#ifndef SHARE_GC_SHENANDOAH_SHENANDOAHELASTICTASK_HPP
#define SHARE_GC_SHENANDOAH_SHENANDOAHELASTICTASK_HPP

#include "gc/shared/workerThread.hpp"
#include "gc/shenandoah/shenandoahTaskqueue.hpp"
#include "runtime/mutex.hpp"

class ShenandoahHeap;
class ShenandoahController;
class ShenandoahTaskTerminator;

/*
 * The code here provides an abstraction over a coordinated termination
 * protocol for a thread work group. Shenandoah uses this idiom to increase
 * the number of workers during a concurrent gc phase when allocation
 * stalls are experienced. All threads in the work group are 'active',
 * however, only N threads will perform work (N = shHeap::eligible_workers).
 * The remaining threads will immediately wait for admission. These threads
 * are woken to check their eligibility after each marking stride completes.
 * If N has increased (in response to an allocation failure), the reserved
 * threads will cease waiting and begin claiming work.
 */

// Holds fields to be shared by elastic tasks, needs to be
// reachable by shController so that _admitted can be increased.
class ShenandoahElasticTaskCoordinator {
  size_t _initial;  // initial count of admitted workers, changes only at reset
  size_t _admitted; // allowed concurrent worker count
  size_t _capable;  // outstanding participants (must be less than or equal to _admitted).
  Monitor _gate;    // serialize admitted/capable changes

public:
  enum AdmissionResult {
    Initial,  // This thread is part of the initial admissions
    Late,     // This thread was admitted later, after the initial batch
    Dismissed // This thread was released, but all the work was complete
  };

  ShenandoahElasticTaskCoordinator();

  // Must read concurrent worker count under _gate to prevent losing updates
  // to concurrent worker count that would be ignored before the reset is complete.
  void reset(const ShenandoahController* controller);

  // Called by mutators when they experience an allocation stall
  void increase_workers(size_t max_concurrent_workers);

  // Called by workers when they have finished (or can no longer work)
  void complete();

  // Called by workers. Blocks if the worker is not allowed to work.
  // Returns an enumerated value indicating the admission outcome.
  AdmissionResult wait_for_admission();

  size_t initial() const {
    return _initial;
  }
private:
  // True when there are no longer participants with remaining work. Must hold _gate lock
  bool is_done() const;
};

class ShenandoahElasticMonotonicTask : public WorkerTask {
protected:
  ShenandoahElasticTaskCoordinator* _coordinator;
  ShenandoahHeap* _heap;

public:
  ShenandoahElasticMonotonicTask(ShenandoahHeap* heap, ShenandoahElasticTaskCoordinator* coordinator, const char* name)
    : WorkerTask(name)
    , _coordinator(coordinator)
    , _heap(heap) {
  }

  ShenandoahElasticMonotonicTask(ShenandoahElasticTaskCoordinator* coordinator, const char* name);

  void work(uint worker_id) override;

protected:
  virtual void do_work(uint worker_id) = 0;

  // Override this to deal with threads that were admitted to work after the
  // initial batch of workers started
  virtual bool on_late_admission(uint worker_id) {
    return true;
  }
};

#endif //SHARE_GC_SHENANDOAH_SHENANDOAHELASTICTASK_HPP
