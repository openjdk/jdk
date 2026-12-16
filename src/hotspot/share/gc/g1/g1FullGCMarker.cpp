/*
 * Copyright (c) 2017, 2026, Oracle and/or its affiliates. All rights reserved.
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

#include "classfile/classLoaderData.hpp"
#include "classfile/classLoaderDataGraph.hpp"
#include "gc/g1/g1FullGCMarker.inline.hpp"
#include "gc/shared/partialArraySplitter.inline.hpp"
#include "gc/shared/partialArrayState.hpp"
#include "gc/shared/referenceProcessor.hpp"
#include "gc/shared/taskTerminator.hpp"
#include "gc/shared/verifyOption.hpp"
#include "memory/iterator.inline.hpp"

G1FullGCMarker::G1FullGCMarker(G1FullCollector* collector,
                               uint worker_id,
                               G1RegionMarkStats* mark_stats) :
    _collector(collector),
    _worker_id(worker_id),
    _bitmap(collector->mark_bitmap()),
    _task_queue(G1CollectedHeap::heap()->task_queue(worker_id)),
    _partial_array_splitter(collector->workers()),
    _mark_closure(this, ClassLoaderData::_claim_stw_fullgc_mark, G1CollectedHeap::heap()->ref_processor_stw()),
    _stack_closure(this),
    _cld_closure(mark_closure(), ClassLoaderData::_claim_stw_fullgc_mark),
    _mark_stats_cache(mark_stats, G1RegionMarkStatsCache::RegionMarkStatsCacheSize) {

  assert(is_task_queue_empty(), "Reused queue must be empty before full GC");
  _task_queue->invalidate_last_stolen_queue_id();

  ClassLoaderDataGraph::verify_claimed_marks_cleared(ClassLoaderData::_claim_stw_fullgc_mark);
  _mark_stats_cache.reset();
}

G1FullGCMarker::~G1FullGCMarker() {
  assert(is_task_queue_empty(), "Must be empty at this point");
}

void G1MarkStackClosure::do_void() { _marker->process_marking_stacks(); }

void G1FullGCMarker::process_partial_array(PartialArrayState* state, bool stolen) {
  PartialArraySplitter::Claim claim =
    _partial_array_splitter.claim(state, task_queue(), stolen);
  process_array_chunk(claim._array, claim._start, claim._end);
}

static uintx calc_array_stride(uint array_len, uint num_threads) {
  precond(num_threads > 0);

  const size_t stride = (array_len + num_threads - 1) / num_threads;
  return clamp(stride, ArrayMarkingMinStride, ObjArrayMarkingStride);
}

void G1FullGCMarker::start_partial_array_processing(objArrayOop obj) {
  precond(obj->is_array_with_oops());
  mark_closure()->do_klass(obj->klass());

  // Don't push empty arrays to avoid unnecessary work.
  const int array_length = obj->length();

  if (array_length == 0) {
    return;
  }

  const uintx stride = calc_array_stride(array_length, _collector->workers());
  PartialArraySplitter::Claim chunk = _partial_array_splitter.start(task_queue(), obj, array_length, stride);

  process_array_chunk(chunk._array, chunk._start, chunk._end);
}

void G1FullGCMarker::complete_marking(G1ScannerTasksQueueSet* task_queues,
                                      TaskTerminator* terminator) {
  do {
    process_marking_stacks();
    ScannerTask stolen_task;
    if (task_queues->steal(_worker_id, stolen_task)) {
      dispatch_task(stolen_task, true);
    }
  } while (!is_task_queue_empty() || !terminator->offer_termination());
}

void G1FullGCMarker::flush_mark_stats_cache() {
  _mark_stats_cache.evict_all();
}
