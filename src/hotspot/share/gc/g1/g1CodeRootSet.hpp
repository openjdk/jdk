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

#ifndef SHARE_GC_G1_G1CODEROOTSET_HPP
#define SHARE_GC_G1_G1CODEROOTSET_HPP

#include "gc/shared/workerThread.hpp"
#include "runtime/atomic.hpp"
#include "utilities/globalDefinitions.hpp"
#include "utilities/growableArray.hpp"

class G1CodeRootSetTable;
class G1HeapRegion;
class NMethodClosure;
class nmethod;

// Implements storage for a set of code roots.
// Insertions require CodeCache_lock or exclusive access at a safepoint.
// Scanning and removal take place at safepoints, separately from insertion.
// Clearing requires exclusive ownership of the region, also during allocation
// outside safepoints.
// Length and memory usage may be read concurrently.
class G1CodeRootSet {
  // Published once on first insertion and retained until this set is destroyed.
  Atomic<G1CodeRootSetTable*> _table;

 public:
  G1CodeRootSet();
  ~G1CodeRootSet();

  // A positive count reserves capacity for a batch including this insertion.
  // Batch insertion requires a safepoint and exclusive access to this set.
  void add(nmethod* method, size_t num_new_code_roots = 0);
  void bulk_remove_or_defer(GrowableArrayCHeap<G1CodeRootSetTable*, mtGC>* deferred, uint num_workers);
  static void bulk_remove_in_parallel(GrowableArrayView<G1CodeRootSetTable*>* tables, WorkerThreads* workers);
  bool contains(nmethod* method);
  void clear();

  // Prepare for MT iteration. Must be called before nmethods_do.
  void reset_table_scanner();
  void nmethods_do(NMethodClosure* blk) const;

  // Remove all nmethods which no longer contain pointers into our "owner" region.
  void clean(G1HeapRegion* owner);

  // Length in elements
  size_t length() const;

  // Memory size in bytes taken by this set.
  size_t mem_size();
};

// All workers visit the deferred tables in the same order, each removing entries
// from its own partition. Counts are combined after the worker task completes.
class G1CodeRootSetDeleteTask : public WorkerTask {
  GrowableArrayView<G1CodeRootSetTable*>* _tables;
  const uint _num_workers;
  const size_t _row_size;
  size_t* _removed;

public:
  G1CodeRootSetDeleteTask(GrowableArrayView<G1CodeRootSetTable*>* tables, uint num_workers);
  ~G1CodeRootSetDeleteTask();
  void work(uint worker_id) override;
  void finish();
};

#endif // SHARE_GC_G1_G1CODEROOTSET_HPP
