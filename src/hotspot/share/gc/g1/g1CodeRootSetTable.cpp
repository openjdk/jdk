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

#include "gc/g1/g1CodeRootSetTable.hpp"
#include "memory/iterator.hpp"
#include "utilities/align.hpp"
#include "utilities/powerOfTwo.hpp"

G1CodeRootSetTable::Entry::Entry(nmethod* method) :
  _value(reinterpret_cast<uintptr_t>(method) | Registered) {
  assert(method != nullptr, "must have a method");
  assert((reinterpret_cast<uintptr_t>(method) & StateMask) == 0, "method must be aligned");
}

G1CodeRootSetTable::G1CodeRootSetTable() :
  _table(nullptr), _size(0), _nregistered(0), _nunregistered(0), _claimed(0) {}

G1CodeRootSetTable::~G1CodeRootSetTable() {
  delete[] _table;
}

size_t G1CodeRootSetTable::first_index(nmethod* method, size_t size) {
  assert(is_power_of_2(size), "invalid capacity");
  // Preserve the address hash used by G1's previous CHT implementation.
  // Robert Jenkins 1996 & Thomas Wang 1997
  // http://web.archive.org/web/20071223173210/http://www.concentric.net/~Ttwang/tech/inthash.htm
  uintptr_t address = reinterpret_cast<uintptr_t>(method);
  uint32_t hash = static_cast<uint32_t>(address);
#ifdef _LP64
  hash ^= static_cast<uint32_t>(address >> 32);
#endif
  hash = ~hash + (hash << 15);
  hash ^= hash >> 12;
  hash += hash << 2;
  hash ^= hash >> 4;
  hash *= 2057;
  hash ^= hash >> 16;
  return hash & (size - 1);
}

size_t G1CodeRootSetTable::next_index(size_t index, size_t size) {
  return (index + 1) & (size - 1);
}

size_t G1CodeRootSetTable::capacity_for(size_t num_entries) {
  // Leave room after a batch so the next insertion does not immediately grow.
  return MAX2(MinCapacity, round_up_power_of_2(num_entries * 2));
}

bool G1CodeRootSetTable::register_entry(Entry* table, size_t size, nmethod* method) {
  size_t index = first_index(method, size);
  for (;;) {
    const Entry entry = table[index];
    if (!entry.registered() && !entry.unregistered()) {
      table[index] = Entry(method);
      return true;
    }
    if (entry.registered() && entry.method() == method) {
      return false;
    }
    // Preserve tombstones until rebuilding, as in ZNMethodTable.
    index = next_index(index, size);
  }
}

void G1CodeRootSetTable::rebuild(size_t new_size) {
  assert(is_power_of_2(new_size) && new_size >= MinCapacity, "invalid capacity");
  assert(length() < new_size, "must leave an empty slot");
  Entry* new_table = new Entry[new_size];
  const size_t old_size = capacity();
  for (size_t i = 0; i < old_size; ++i) {
    if (_table[i].registered()) {
      register_entry(new_table, new_size, _table[i].method());
    }
  }
  delete[] _table;
  _table = new_table;
  _size.store_relaxed(new_size);
  _nunregistered = 0;
}

void G1CodeRootSetTable::rebuild_if_needed(size_t num_new_entries) {
  const size_t size = capacity();
  const size_t projected_entries = length() + num_new_entries;
  const size_t shrink_threshold = static_cast<size_t>(size * 0.30);
  const size_t prune_threshold = static_cast<size_t>(size * 0.65);
  const size_t grow_threshold = static_cast<size_t>(size * 0.70);

  if (size == 0 || projected_entries > grow_threshold) {
    // Recheck current occupancy here, with exclusive access, rather than
    // returning a growth hint for a later operation.
    rebuild(capacity_for(projected_entries));
  } else if (_nunregistered != 0 && projected_entries < shrink_threshold && size > MinCapacity) {
    // Do not undo a batch reservation while the batch is being inserted.
    rebuild(capacity_for(projected_entries));
  } else if (projected_entries + _nunregistered > grow_threshold) {
    rebuild(projected_entries < prune_threshold ? size : capacity_for(projected_entries));
  }
}

bool G1CodeRootSetTable::insert(nmethod* method, size_t num_new_entries) {
  assert(num_new_entries > 0, "count must include this insertion");
  if (num_new_entries == 1 && contains(method)) {
    return false;
  }
  rebuild_if_needed(num_new_entries);
  if (!register_entry(_table, capacity(), method)) {
    return false;
  }
  _nregistered.store_relaxed(length() + 1);
  return true;
}

bool G1CodeRootSetTable::contains(nmethod* method) const {
  if (length() == 0) {
    return false;
  }
  const size_t size = capacity();
  size_t index = first_index(method, size);
  for (;;) {
    const Entry entry = _table[index];
    if (!entry.registered() && !entry.unregistered()) {
      return false;
    }
    if (entry.registered() && entry.method() == method) {
      return true;
    }
    index = next_index(index, size);
  }
}

void G1CodeRootSetTable::clear() {
  delete[] _table;
  _table = nullptr;
  _size.store_relaxed(0);
  _nregistered.store_relaxed(0);
  _nunregistered = 0;
  _claimed.store_relaxed(0);
}

void G1CodeRootSetTable::nmethods_do(NMethodClosure* closure, size_t start, size_t end) const {
  for (size_t i = start; i < end; ++i) {
    if (_table[i].registered()) {
      closure->do_nmethod(_table[i].method());
    }
  }
}

void G1CodeRootSetTable::reset_table_scanner() {
  _claimed.store_relaxed(0);
}

void G1CodeRootSetTable::scan_in_parallel(NMethodClosure* closure) const {
  if (length() == 0) {
    return;
  }
  // Match ZNMethodTableIteration: claim two cache lines of entries at a time.
  const size_t partition_size = 2 * DEFAULT_CACHE_LINE_SIZE / sizeof(Entry);
  const size_t size = capacity();
  for (;;) {
    size_t start = _claimed.fetch_then_add(partition_size);
    if (start >= size) {
      return;
    }
    nmethods_do(closure, start, MIN2(start + partition_size, size));
  }
}

size_t G1CodeRootSetTable::partition_start(uint partition, uint num_partitions) const {
  assert(partition <= num_partitions, "invalid partition");
  const size_t size = capacity();
  const size_t entries_per_line = DEFAULT_CACHE_LINE_SIZE / sizeof(Entry);
  const size_t lines = align_up(size, entries_per_line) / entries_per_line;
  const size_t line = (lines / num_partitions) * partition + MIN2(size_t(partition), lines % num_partitions);
  return MIN2(line * entries_per_line, size);
}

void G1CodeRootSetTable::finish_remove(size_t removed) {
  assert(removed <= length(), "removed too many entries");
  _nregistered.store_relaxed(length() - removed);
  _nunregistered += removed;
}
