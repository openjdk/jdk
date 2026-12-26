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

#ifndef SHARE_GC_G1_G1CODEROOTSETTABLE_HPP
#define SHARE_GC_G1_G1CODEROOTSETTABLE_HPP

#include "memory/allocation.hpp"
#include "runtime/atomic.hpp"
#include "utilities/globalDefinitions.hpp"

class NMethodClosure;
class nmethod;

// Based on ZGC's ZNMethodTable and ZNMethodTableEntry in
// gc/z/zNMethodTable.cpp and gc/z/zNMethodTableEntry.hpp. Reuses their linear
// probing and tombstone deletion, with lazy allocation and a smaller minimum
// capacity for G1's per-region sets. Capacity reservation is part of insertion.
//
// Callers serialize insertion and resizing, and exclude mutations while looking
// up or scanning entries. Removal can operate on disjoint partitions, followed
// by a single update of the entry counts. Length and memory usage may be read
// concurrently. Parallel scanning uses a shared partition claim counter.
class G1CodeRootSetTable : public CHeapObj<mtGC> {
  NONCOPYABLE(G1CodeRootSetTable);

  class Entry : public CHeapObj<mtGC> {
    enum : uintptr_t {
      Registered = 1,
      Unregistered = 2,
      StateMask = Registered | Unregistered
    };

    uintptr_t _value;

  public:
    Entry() : _value(0) {}
    explicit Entry(nmethod* method);

    bool registered() const { return (_value & Registered) != 0; }
    bool unregistered() const { return (_value & Unregistered) != 0; }
    nmethod* method() const { return reinterpret_cast<nmethod*>(_value & ~StateMask); }
    void unregister() { _value = Unregistered; }
  };

  static constexpr size_t MinCapacity = 4;

  Entry* _table;
  // Read concurrently by memory accounting and policy sampling. Writers are
  // serialized, so count updates do not need atomic read-modify-write operations.
  Atomic<size_t> _size;
  Atomic<size_t> _nregistered;
  size_t _nunregistered;
  mutable Atomic<size_t> _claimed;

  static size_t first_index(nmethod* method, size_t size);
  static size_t next_index(size_t index, size_t size);
  static size_t capacity_for(size_t num_entries);
  static bool register_entry(Entry* table, size_t size, nmethod* method);

  void rebuild(size_t new_size);
  void rebuild_if_needed(size_t num_new_entries);
  size_t partition_start(uint partition, uint num_partitions) const;
  void nmethods_do(NMethodClosure* closure, size_t start, size_t end) const;

public:
  G1CodeRootSetTable();
  ~G1CodeRootSetTable();

  // The count includes this insertion and can reserve space for a whole batch.
  bool insert(nmethod* method, size_t num_new_entries = 1);
  bool contains(nmethod* method) const;
  void clear();
  void reset_table_scanner();
  void scan_in_parallel(NMethodClosure* closure) const;

  // Each worker owns a disjoint range of entries. No resizing or count updates
  // may occur until all partitions have completed.
  template <class EVAL>
  size_t remove_if(EVAL& eval, uint worker_id, uint num_workers) {
    assert(num_workers > 0 && worker_id < num_workers, "invalid worker");
    const size_t start = partition_start(worker_id, num_workers);
    const size_t end = partition_start(worker_id + 1, num_workers);
    size_t removed = 0;
    for (size_t i = start; i < end; ++i) {
      if (_table[i].registered() && eval(_table[i].method())) {
        _table[i].unregister();
        ++removed;
      }
    }
    return removed;
  }

  // Called once after every removal partition has finished.
  void finish_remove(size_t removed);

  size_t length() const { return _nregistered.load_relaxed(); }
  size_t capacity() const { return _size.load_relaxed(); }
  size_t mem_size() const { return sizeof(*this) + capacity() * sizeof(Entry); }
};

#endif // SHARE_GC_G1_G1CODEROOTSETTABLE_HPP
