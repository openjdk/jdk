/*
 * Copyright (c) 2016, 2021, Red Hat, Inc. All rights reserved.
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


#include "gc/shared/suspendibleThreadSet.hpp"
#include "gc/shenandoah/shenandoahHeap.inline.hpp"
#include "gc/shenandoah/shenandoahTaskqueue.inline.hpp"
#include "logging/log.hpp"
#include "memory/memoryReserver.hpp"
#include "runtime/atomicAccess.hpp"
#include "runtime/mutexLocker.hpp"
#include "runtime/os.hpp"
#include "utilities/align.hpp"
#include "utilities/spinYield.hpp"

bool ShenandoahTaskQueueStack::is_empty() {
  return _top == 0;
}

void ShenandoahTaskQueueStack::clear() {
  _top = 0;
}

void ShenandoahTaskQueue::online() {
  assert(!is_online(), "Should be offline");
  attach(_qs->pick_free());
  _online.release_store(true);
}

void ShenandoahTaskQueue::offline() {
  assert(is_online(), "Should be online");
  detach();
  _online.release_store(false);
}

bool ShenandoahTaskQueue::is_online() {
  return _online.load_acquire();
}

bool ShenandoahTaskQueue::is_empty() {
  // This is the only place where we can read the value externally,
  // make sure the read is atomic. Under concurrent update, this races
  // with the actual update, which makes the answer non-precise.
  return AtomicAccess::load(&_stack_top) == 0;
}

void ShenandoahTaskQueue::clear() {
  _stack_top = 0;
  _stack->clear();
}

void ShenandoahTaskQueue::flush() {
  detach();
  attach(_qs->pick_free());
}

void ShenandoahTaskQueue::push_slow(ShenandoahTask task) {
  // Local push rejected, our stack is full.
  // Split out work from our stack and push locally.
  bool share_succ = share();
  assert(share_succ, "Must succeed");
  bool push_succ = ShenandoahTaskQueueStack::push(_stack_tasks, _stack_top, task);
  assert(push_succ, "Must succeed");
}

bool ShenandoahTaskQueue::pop_slow(ShenandoahTask& task) {
  // Local pop rejected, our stack is empty.
  // Look for shared work and toss our stack to free list.
  auto stack = _qs->pick_shared();
  if (stack == nullptr) {
    return false;
  }
  detach();
  attach(stack);
  bool pop_succ = ShenandoahTaskQueueStack::pop(_stack_tasks, _stack_top, task);
  assert(pop_succ, "Must succeed");
  return pop_succ;
}

void ShenandoahTaskQueue::share_slow() {
  // Slice the top of our stack, keep it to ourselves, share the excess.
  auto top_stack = _qs->pick_free();
  ShenandoahTaskQueueStack::slice_top(_stack_tasks, _stack_top, top_stack);
  detach();
  attach(top_stack);
}

ShenandoahTaskQueueSegment* ShenandoahTaskQueueSegment::create() {
  size_t bytes = size_in_bytes();
  ReservedSpace rs = MemoryReserver::reserve(bytes, os::vm_allocation_granularity(), os::vm_page_size(), mtGC);
  if (!rs.is_reserved()) {
    vm_exit_out_of_memory(bytes, OOM_MMAP_ERROR, "Cannot reserve task queue segment");
  }
  os::commit_memory_or_exit(rs.base(), rs.size(), !ExecMem, "Cannot commit task queue segment");
  return new (rs.base()) ShenandoahTaskQueueSegment(rs);
}

void ShenandoahTaskQueueSegment::destroy(ShenandoahTaskQueueSegment* seg) {
  ReservedSpace rs = seg->_rs;
  seg->~ShenandoahTaskQueueSegment();
  MemoryReserver::release(rs);
}

size_t ShenandoahTaskQueueSegment::size_in_bytes() {
  return align_up(sizeof(ShenandoahTaskQueueSegment), os::vm_allocation_granularity());
}

ShenandoahTaskQueueSegment::ShenandoahTaskQueueSegment(ReservedSpace& rs) :
  _free_bm(right_n_bits<uint64_t>(SEGMENT_SIZE)), _shared_bm(0), _next(nullptr), _rs(rs) {
  for (size_t i = 0; i < SEGMENT_SIZE; i++) {
    new (&_stacks[i]) ShenandoahTaskQueueStack(this);
  }
}

void ShenandoahTaskQueueSegment::clear() {
  uint64_t shared = _shared_bm.load_relaxed();
  for (int i = 0; i < SEGMENT_SIZE; i++) {
    if ((shared & nth_bit<uint64_t>(i)) != 0) {
      _stacks[i].clear();
    }
  }
  _shared_bm.store_relaxed(0);
  _free_bm.or_then_fetch(shared, memory_order_relaxed);
}

bool ShenandoahTaskQueueSegment::is_fully_free() const {
  return _shared_bm.load_relaxed() == 0 &&
         _free_bm.load_relaxed() == right_n_bits<uint64_t>(SEGMENT_SIZE);
}

ShenandoahTaskQueueSet::ShenandoahTaskQueueSet(uint queue_count) :
  _queue_count(queue_count), _active_workers(0), _num_segments(0), _peak_scan_depth(0),  _shared_count(0) {
  assert(queue_count > 0, "At least one queue");

  size_t bytes = align_up(_queue_count * TQ_GRANULE, os::vm_allocation_granularity());
  _queues_rs = MemoryReserver::reserve(bytes, os::vm_allocation_granularity(), os::vm_page_size(), mtGC);
  if (!_queues_rs.is_reserved()) {
    vm_exit_out_of_memory(bytes, OOM_MMAP_ERROR, "Cannot reserve task queue set");
  }
  os::commit_memory_or_exit(_queues_rs.base(), _queues_rs.size(), !ExecMem, "Cannot commit task queue set");

  for (uint i = 0; i < _queue_count; i++) {
    new (queue_raw(i)) ShenandoahTaskQueue(this);
  }
}

ShenandoahTaskQueueSet::~ShenandoahTaskQueueSet() {
  for (uint i = 0; i < _queue_count; i++) {
    ShenandoahTaskQueue* q = queue_raw(i);
    if (q->is_online()) {
      q->offline();
    }
  }
  MemoryReserver::release(_queues_rs);

  ShenandoahTaskQueueSegment* cur = _segments_head.load_acquire();
  while (cur != nullptr) {
    ShenandoahTaskQueueSegment* next = cur->next();
    ShenandoahTaskQueueSegment::destroy(cur);
    cur = next;
  }
}

bool ShenandoahTaskQueueSet::is_empty() {
  for (uint i = 0; i < _active_workers.load_relaxed(); i++) {
    ShenandoahTaskQueue* q = queue(i);
    if (!q->is_empty()) {
      return false;
    }
  }
  return has_no_shared_work();
}

void ShenandoahTaskQueueSet::clear() {
  for (uint i = 0; i < _active_workers.load_relaxed(); i++) {
    queue(i)->clear();
  }

  ShenandoahTaskQueueSegment* cur = _segments_head.load_acquire();
  while (cur != nullptr) {
    cur->clear();
    cur = cur->next();
  }
  _shared_count.store_relaxed(0);
  _peak_scan_depth.store_relaxed(0);
}

void ShenandoahTaskQueueSet::trim() {
  assert(is_empty(), "Only safe when queue is quiescent/empty");

  size_t num_segments = _num_segments.load_relaxed();
  if (num_segments == 0) {
    return;
  }

  // Make queues reacquire their chunks from the head.
  flush();

  // Simple hysteresis: trim to half the excess segments.
  size_t min_for_queues = _queue_count / ShenandoahTaskQueueSegment::SEGMENT_SIZE + 1;
  size_t peak = _peak_scan_depth.load_relaxed();
  size_t keep = MAX2((peak + num_segments) / 2, min_for_queues);
  _peak_scan_depth.store_relaxed(0);

  // Delete free segments.
  ShenandoahTaskQueueSegment* prev = nullptr;
  ShenandoahTaskQueueSegment* cur = _segments_head.load_acquire();
  while (num_segments > keep && cur != nullptr) {
    ShenandoahTaskQueueSegment* next = cur->next();
    if (cur->is_fully_free()) {
      if (prev == nullptr) {
        _segments_head.release_store(next);
      } else {
        prev->set_next(next);
      }
      ShenandoahTaskQueueSegment::destroy(cur);
      num_segments--;
    } else {
      prev = cur;
    }
    cur = next;
  }
  size_t trimmed = _num_segments.load_relaxed() - num_segments;
  _num_segments.release_store(num_segments);

  log_info(gc, ergo)("Task queues: %zu segments trimmed, %zu (%zuK) segments remain",
    trimmed, num_segments, num_segments * ShenandoahTaskQueueSegment::size_in_bytes() / K);
}

void ShenandoahTaskQueueSet::resize(uint new_active) {
  assert(new_active > 0 && new_active <= _queue_count, "Must be");
  uint cur_active = _active_workers.load_relaxed();

  // If anything changed, flush the work, online newly active queues, offline newly dormant queues.
  if (cur_active != new_active) {
    for (uint i = 0; i < cur_active; i++) {
      queue(i)->flush();
    }
    for (uint i = cur_active; i < new_active; i++) {
      ShenandoahTaskQueue* q = queue_raw(i);
      assert(!q->is_online(), "Must be offline");
      q->online();
    }
    for (uint i = new_active; i < cur_active; i++) {
      queue(i)->offline();
    }
    _active_workers.store_relaxed(new_active);
  }

#ifdef ASSERT
  for (uint i = 0; i < _queue_count; i++) {
    if (i < new_active) {
      assert(queue_raw(i)->is_online(), "Must be online");
    } else {
      assert(!queue_raw(i)->is_online(), "Must be offline");
    }
  }
#endif
}

void ShenandoahTaskQueueSet::flush() {
  for (uint i = 0; i < _active_workers.load_relaxed(); i++) {
    queue(i)->flush();
  }
}

ShenandoahTaskTerminator::ShenandoahTaskTerminator(uint workers, ShenandoahTaskQueueSet *queues) :
  _heap(ShenandoahHeap::heap()), _queues(queues), _active_workers(workers),
  _lock(Mutex::nosafepoint, "ShenandoahTaskTerminator_lock") {}

bool ShenandoahTaskTerminator::offer_termination(bool cancellable) {
  assert(_active_workers.load_relaxed() > 0, "Sanity");
  _active_workers.fetch_then_sub(1u, memory_order_seq_cst);

  // Optimistic: Try to spin a little before taking a lock.
  for (size_t s = 0; s < MAX_SPINS; s++) {
    switch (step(cancellable)) {
      case Terminate: return true;
      case Resume:    return false;
      case Spin:      SpinPause(); break;
      case Retry:     break;
    }
  }

  // Need to leave the STS here otherwise it might block safepoints.
  // Do it after the spins to avoid trashing the global STS lock.
  // This delays TTSP a bit, but provides faster termination.
  SuspendibleThreadSetLeaver stsl(cancellable);

  // Pessimistic: take a lock and spin hard inside of it. It naturally
  // allows a single spinner to check the conditions for everyone parked.
  MutexLocker ml(&_lock, Mutex::_no_safepoint_check_flag);
  SpinYield sw;
  while (true) {
    switch (step(cancellable)) {
      case Terminate: return true;
      case Resume:    return false;
      case Spin:      sw.wait(); break;
      case Retry:     break;
    }
  }
}

bool ShenandoahTaskTerminator::try_join() {
  uint active = _active_workers.load_relaxed();
  while (active != 0) {
    if (_active_workers.compare_set(active, active + 1, memory_order_seq_cst)) {
      return true;
    }
    active = _active_workers.load_relaxed();
  }
  return false;
}
