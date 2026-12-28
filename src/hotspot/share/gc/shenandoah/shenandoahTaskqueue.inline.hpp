/*
 * Copyright (c) 2016, 2019, Red Hat, Inc. All rights reserved.
 * Copyright (c) 2024, 2026, Oracle and/or its affiliates. All rights reserved.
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

#ifndef SHARE_GC_SHENANDOAH_SHENANDOAHTASKQUEUE_INLINE_HPP
#define SHARE_GC_SHENANDOAH_SHENANDOAHTASKQUEUE_INLINE_HPP

#include "gc/shenandoah/shenandoahTaskqueue.hpp"

#include "gc/shenandoah/shenandoahHeap.inline.hpp"
#include "runtime/atomic.hpp"
#include "runtime/atomicAccess.hpp"
#include "utilities/checkedCast.hpp"
#include "utilities/count_leading_zeros.hpp"
#include "utilities/count_trailing_zeros.hpp"
#include "utilities/debug.hpp"
#include "utilities/globalDefinitions.hpp"

inline bool ShenandoahTaskQueueStack::push(ShenandoahTask* tasks, size_t& top, ShenandoahTask task) {
  if (top < MAX_SIZE) {
    tasks[top++] = task;
    return true;
  }
  return false;
}

inline bool ShenandoahTaskQueueStack::pop(ShenandoahTask* tasks, size_t& top, ShenandoahTask& task) {
  if (top > 0) {
    task = tasks[--top];
    return true;
  }
  return false;
}

inline void ShenandoahTaskQueueStack::slice_top(ShenandoahTask* tasks, size_t& top, ShenandoahTaskQueueStack* to_stack) {
  assert(to_stack->is_empty(), "Must be empty");
  size_t slice = top / 2;
  top -= slice;
  to_stack->_top = slice;
  memcpy(to_stack->_tasks, &tasks[top], slice * sizeof(ShenandoahTask));
}

inline void ShenandoahTaskQueue::attach(ShenandoahTaskQueueStack* stack) {
  assert(_stack == nullptr, "Must be");
  assert(_stack_tasks == nullptr, "Must be");
  assert(_stack_top == 0, "Must be");
  _stack = stack;
  _stack_tasks = stack->_tasks;
  _stack_top = stack->_top;
}

inline void ShenandoahTaskQueue::detach() {
  _stack->_top = _stack_top;
  if (_stack_top == 0) {
    _qs->mark_free(_stack);
  } else {
    _qs->mark_shared(_stack);
  }
  _stack = nullptr;
  _stack_tasks = nullptr;
  _stack_top = 0;
}

inline void ShenandoahTaskQueue::push(ShenandoahTask task) {
  if (ShenandoahTaskQueueStack::push(_stack_tasks, _stack_top, task)) {
    return;
  }
  push_slow(task);
}

inline bool ShenandoahTaskQueue::pop(ShenandoahTask &task) {
  if (ShenandoahTaskQueueStack::pop(_stack_tasks, _stack_top, task)) {
    return true;
  }
  return pop_slow(task);
}

inline bool ShenandoahTaskQueue::share() {
  if (ShenandoahTaskQueueStack::can_slice(_stack_top)) {
    share_slow();
    return true;
  }
  return false;
}

inline ShenandoahTaskQueueStack* ShenandoahTaskQueueSegment::pick(Atomic<uint64_t>* bm, bool reverse) {
  uint64_t cur = bm->load_relaxed();
  while (cur != 0) {
    int idx = reverse ? (BitsPerLong - 1 - count_leading_zeros(cur)) : count_trailing_zeros(cur);
    uint64_t prev = bm->compare_exchange(cur, cur & ~nth_bit<uint64_t>(idx), memory_order_acquire);
    if (prev == cur) {
      return &_stacks[idx];
    }
    cur = prev;
  }
  return nullptr;
}

inline void ShenandoahTaskQueueSegment::mark(ShenandoahTaskQueueStack* stack, Atomic<uint64_t>* bm) {
  assert(stack->segment() == this, "Stack must belong to this segment");
  uint64_t mask = nth_bit<uint64_t>(checked_cast<int>(stack - _stacks));
  assert((_shared_bm.load_relaxed() & mask) == 0, "Must not be shared");
  assert((_free_bm.load_relaxed() & mask) == 0, "Must not be free");
  bm->fetch_then_or(mask, memory_order_release);
}

ShenandoahTaskQueueStack* ShenandoahTaskQueueSegment::pick_shared() {
  return pick(&_shared_bm, true);
}

ShenandoahTaskQueueStack* ShenandoahTaskQueueSegment::pick_free() {
  return pick(&_free_bm, false);
}

void ShenandoahTaskQueueSegment::mark_shared(ShenandoahTaskQueueStack* stack) {
  mark(stack, &_shared_bm);
}

void ShenandoahTaskQueueSegment::mark_free(ShenandoahTaskQueueStack* stack) {
  mark(stack, &_free_bm);
}

inline bool ShenandoahTaskQueueSet::has_shared_work() {
  return _shared_count.load_relaxed() != 0;
}

inline bool ShenandoahTaskQueueSet::has_no_shared_work() {
  return _shared_count.load_relaxed() == 0;
}

inline bool ShenandoahTaskQueueSet::is_starving() {
  return _shared_count.load_relaxed() < _active_workers.load_relaxed() * TARGET_STACKS_PER_WORKER;
}

inline ShenandoahTaskQueueStack* ShenandoahTaskQueueSet::pick_shared() {
  if (_shared_count.load_relaxed() == 0) {
    return nullptr;
  }
  ShenandoahTaskQueueSegment* cur = _segments_head.load_acquire();
  while (cur != nullptr) {
    auto stack = cur->pick_shared();
    if (stack != nullptr) {
      _shared_count.fetch_then_sub((size_t)1, memory_order_seq_cst);
      return stack;
    }
    cur = cur->next();
  }
  return nullptr;
}

inline ShenandoahTaskQueueStack* ShenandoahTaskQueueSet::pick_free() {
  while (true) {
    ShenandoahTaskQueueSegment* head = _segments_head.load_acquire();
    ShenandoahTaskQueueSegment* cur = head;
    size_t depth = 1;
    while (cur != nullptr) {
      auto stack = cur->pick_free();
      if (stack != nullptr) {
        update_peak(depth);
        return stack;
      }
      cur = cur->next();
      depth++;
    }
    try_grow(head);
  }
}

inline void ShenandoahTaskQueueSet::update_peak(size_t depth) {
  size_t current_peak;
  while (depth > (current_peak = _peak_scan_depth.load_relaxed())) {
    _peak_scan_depth.compare_set(current_peak, depth, memory_order_relaxed);
  }
}

inline void ShenandoahTaskQueueSet::mark_shared(ShenandoahTaskQueueStack* stack) {
  assert(!stack->is_empty(), "Do not share empty stacks");
  // For the sake of proper termination, we need to bump shared work count
  // before publishing the stack.
  _shared_count.fetch_then_add((size_t)1, memory_order_seq_cst);
  stack->segment()->mark_shared(stack);
}

inline void ShenandoahTaskQueueSet::mark_free(ShenandoahTaskQueueStack* stack) {
  assert(stack->is_empty(), "Do not free non-empty stacks");
  stack->segment()->mark_free(stack);
}

inline ShenandoahTaskQueue* ShenandoahTaskQueueSet::queue(uint i) {
  // Need to check online status to get acquire/release for queue state.
  ShenandoahTaskQueue* q = queue_raw(i);
  if (q->is_online()) {
    return q;
  }
  assert(false, "Queue %u must be online; %u workers active", i, _active_workers.load_relaxed());
  return nullptr;
}

inline ShenandoahTaskQueue* ShenandoahTaskQueueSet::queue_raw(uint i) {
  assert(i < _queue_count, "OOB");
  return reinterpret_cast<ShenandoahTaskQueue*>(_queues_rs.base() + i * TQ_GRANULE);
}

void ShenandoahTaskQueueSet::try_grow(ShenandoahTaskQueueSegment* seen_head) {
  if (_segments_head.load_acquire() != seen_head) {
    // Head already moved, let caller rescan before creating segments.
    return;
  }

  // Create the segment and link it. Under contention, several threads may succeed
  // to install their segments. This is a tradeoff for avoiding mmap churn.
  // The temporary spike under contention would be managed by trimming code later.
  ShenandoahTaskQueueSegment* cand = ShenandoahTaskQueueSegment::create();
  while (true) {
    auto head = _segments_head.load_acquire();
    cand->set_next(head);
    if (_segments_head.compare_set(head, cand, memory_order_seq_cst)) {
      _num_segments.fetch_then_add((size_t)1, memory_order_seq_cst);
      break;
    }
  }
}

ShenandoahTaskTerminator::Action ShenandoahTaskTerminator::step(bool cancellable) {
  uint active = _active_workers.load_acquire();
  if (active == 0) {
    // Consensus: everyone agrees to terminate. Zero active workers condition is sticky,
    // so no workers can resume and publish more work.
    assert(_queues->has_no_shared_work(), "No more shared work");
    return Terminate;
  }
  if (cancellable && _heap->cancelled_gc()) {
    // Requested cancellation
    return Terminate;
  }
  if (_queues->has_shared_work()) {
    // New work appeared, try to resume. We have already checked active is not zero,
    // so this update leaves zero active workers condition sticky, and we are not
    // flipping the terminator back from termination consensus.
    assert(active > 0, "Must be");
    if (_active_workers.compare_set(active, active + 1, memory_order_seq_cst)) {
      return Resume;
    } else {
      return Retry;
    }
  }
  return Spin;
}

#endif // SHARE_GC_SHENANDOAH_SHENANDOAHTASKQUEUE_INLINE_HPP
