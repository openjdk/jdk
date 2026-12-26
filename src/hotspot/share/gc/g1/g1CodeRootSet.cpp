/*
 * Copyright (c) 2014, 2026, Oracle and/or its affiliates. All rights reserved.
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

#include "code/nmethod.hpp"
#include "gc/g1/g1CodeRootSet.hpp"
#include "gc/g1/g1CodeRootSetTable.hpp"
#include "gc/g1/g1HeapRegion.hpp"
#include "memory/allocation.hpp"
#include "memory/iterator.hpp"
#include "oops/oop.inline.hpp"
#include "runtime/mutexLocker.hpp"
#include "utilities/align.hpp"

size_t G1CodeRootSet::length() const {
  G1CodeRootSetTable* table = _table.load_acquire();
  return table == nullptr ? 0 : table->length();
}

void G1CodeRootSet::add(nmethod* method, size_t num_new_code_roots) {
  assert_locked_or_safepoint(CodeCache_lock);
  if (num_new_code_roots != 0) {
    assert_at_safepoint();
  }
  G1CodeRootSetTable* table = _table.load_acquire();
  if (table == nullptr) {
    table = new G1CodeRootSetTable();
    // Insertions are already serialized. Publish once for concurrent readers
    // of length and memory usage, and retain the table until set destruction.
    _table.release_store(table);
  }
  table->insert(method, MAX2(size_t(1), num_new_code_roots));
}

G1CodeRootSet::G1CodeRootSet() : _table(nullptr) {}

G1CodeRootSet::~G1CodeRootSet() {
  delete _table.load_relaxed();
}

class G1IsUnlinkedCodeRoot : public StackObj {
public:
  bool operator()(nmethod* method) const {
    return method->is_unlinked();
  }
};

void G1CodeRootSet::bulk_remove_or_defer(GrowableArrayCHeap<G1CodeRootSetTable*, mtGC>* deferred,
                                         uint num_workers) {
  assert_at_safepoint();
  G1CodeRootSetTable* table = _table.load_acquire();
  if (table == nullptr || table->length() == 0) {
    return;
  }
  // Small tables are cheaper to handle with the worker that owns the region.
  constexpr size_t ParallelRemoveThreshold = 1024;
  if (num_workers > 1 && table->capacity() >= ParallelRemoveThreshold) {
    deferred->append(table);
  } else {
    G1IsUnlinkedCodeRoot eval;
    table->finish_remove(table->remove_if(eval, 0, 1));
  }
}

void G1CodeRootSet::bulk_remove_in_parallel(GrowableArrayView<G1CodeRootSetTable*>* tables,
                                            WorkerThreads* workers) {
  assert_at_safepoint();
  if (tables->is_empty()) {
    return;
  }
  G1CodeRootSetDeleteTask task(tables, workers->active_workers());
  workers->run_task(&task);
  task.finish();
}

G1CodeRootSetDeleteTask::G1CodeRootSetDeleteTask(GrowableArrayView<G1CodeRootSetTable*>* tables,
                                                 uint num_workers) :
  WorkerTask("G1 Remove Unlinked NMethods From Large Code Root Sets"),
  _tables(tables),
  _num_workers(num_workers),
  // Separate counters written by different workers, including when the
  // allocation itself begins partway through a cache line.
  _row_size(align_up(size_t(tables->length()), size_t(DEFAULT_CACHE_LINE_SIZE / sizeof(size_t))) +
            DEFAULT_CACHE_LINE_SIZE / sizeof(size_t)),
  _removed(NEW_C_HEAP_ARRAY(size_t, _row_size * num_workers, mtGC)) {}

G1CodeRootSetDeleteTask::~G1CodeRootSetDeleteTask() {
  FREE_C_HEAP_ARRAY(_removed);
}

void G1CodeRootSetDeleteTask::work(uint worker_id) {
  G1IsUnlinkedCodeRoot eval;
  size_t* removed = _removed + worker_id * _row_size;
  for (int i = 0; i < _tables->length(); ++i) {
    G1CodeRootSetTable* table = _tables->at(i);
    removed[i] = table->remove_if(eval, worker_id, _num_workers);
  }
}

void G1CodeRootSetDeleteTask::finish() {
  for (int i = 0; i < _tables->length(); ++i) {
    size_t total = 0;
    for (uint worker = 0; worker < _num_workers; ++worker) {
      total += _removed[worker * _row_size + i];
    }
    _tables->at(i)->finish_remove(total);
  }
}

bool G1CodeRootSet::contains(nmethod* method) {
  assert_locked_or_safepoint(CodeCache_lock);
  G1CodeRootSetTable* table = _table.load_acquire();
  return table != nullptr && table->contains(method);
}

void G1CodeRootSet::clear() {
  G1CodeRootSetTable* table = _table.load_acquire();
  if (table != nullptr) {
    table->clear();
  }
}

size_t G1CodeRootSet::mem_size() {
  G1CodeRootSetTable* table = _table.load_acquire();
  return sizeof(*this) + (table == nullptr ? 0 : table->mem_size());
}

void G1CodeRootSet::reset_table_scanner() {
  assert_at_safepoint();
  G1CodeRootSetTable* table = _table.load_acquire();
  if (table != nullptr) {
    table->reset_table_scanner();
  }
}

void G1CodeRootSet::nmethods_do(NMethodClosure* blk) const {
  assert_at_safepoint();
  G1CodeRootSetTable* table = _table.load_acquire();
  if (table != nullptr) {
    table->scan_in_parallel(blk);
  }
}

class CleanCallback : public StackObj {
  NONCOPYABLE(CleanCallback); // _nmethod_cl refers to this object's _detector.

  class PointsIntoHRDetectionClosure : public OopClosure {
    G1HeapRegion* _hr;

    template <typename T>
    void do_oop_work(T* p) {
      if (_hr->is_in(RawAccess<>::oop_load(p))) {
        _points_into = true;
      }
    }

   public:
    bool _points_into;
    PointsIntoHRDetectionClosure(G1HeapRegion* hr) : _hr(hr), _points_into(false) {}

    void do_oop(narrowOop* o) { do_oop_work(o); }

    void do_oop(oop* o) { do_oop_work(o); }
  };

  PointsIntoHRDetectionClosure _detector;
  NMethodToOopClosure _nmethod_cl;

 public:
  CleanCallback(G1HeapRegion* hr) : _detector(hr), _nmethod_cl(&_detector, !NMethodToOopClosure::FixRelocations) {}

  bool operator()(nmethod* method) {
    _detector._points_into = false;
    _nmethod_cl.do_nmethod(method);
    return !_detector._points_into;
  }
};

void G1CodeRootSet::clean(G1HeapRegion* owner) {
  assert_at_safepoint();
  G1CodeRootSetTable* table = _table.load_acquire();
  if (table != nullptr) {
    CleanCallback eval(owner);
    table->finish_remove(table->remove_if(eval, 0, 1));
  }
}
