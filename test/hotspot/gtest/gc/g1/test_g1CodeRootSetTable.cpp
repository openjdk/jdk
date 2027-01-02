/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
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
#include "gc/shared/workerThread.hpp"
#include "memory/iterator.hpp"
#include "unittest.hpp"

static nmethod* test_method(size_t index) {
  // Only pointer identity is used. No nmethod is dereferenced by these tests.
  return reinterpret_cast<nmethod*>((index + 1) * 8);
}

class MatchCodeRoot {
  nmethod* _method;

public:
  explicit MatchCodeRoot(nmethod* method) : _method(method) {}
  bool operator()(nmethod* method) const { return method == _method; }
};

// Exercise the same partition removal and count update used by G1.
static bool remove_code_root(G1CodeRootSetTable& table, nmethod* method) {
  MatchCodeRoot match(method);
  size_t removed = table.remove_if(match, 0, 1);
  table.finish_remove(removed);
  return removed != 0;
}

TEST_VM(G1CodeRootSetTable, lazy_allocation_and_duplicates) {
  G1CodeRootSetTable table;
  EXPECT_EQ(size_t(0), table.capacity());
  EXPECT_EQ(sizeof(table), table.mem_size());
  EXPECT_FALSE(table.contains(test_method(0)));
  EXPECT_FALSE(remove_code_root(table, test_method(0)));

  EXPECT_TRUE(table.insert(test_method(0)));
  const size_t capacity = table.capacity();
  EXPECT_FALSE(table.insert(test_method(0)));
  EXPECT_EQ(size_t(1), table.length());
  EXPECT_EQ(capacity, table.capacity());

  table.clear();
  EXPECT_EQ(size_t(0), table.length());
  EXPECT_EQ(size_t(0), table.capacity());
  EXPECT_EQ(sizeof(table), table.mem_size());
  EXPECT_TRUE(table.insert(test_method(0)));
}

TEST_VM(G1CodeRootSetTable, batch_reservation) {
  G1CodeRootSetTable table;
  constexpr size_t BatchSize = 1000;
  ASSERT_TRUE(table.insert(test_method(0), BatchSize));
  const size_t capacity = table.capacity();
  for (size_t i = 1; i < BatchSize; ++i) {
    ASSERT_TRUE(table.insert(test_method(i)));
    ASSERT_EQ(capacity, table.capacity()) << "batch reservation must be retained";
  }
  EXPECT_EQ(BatchSize, table.length());

  ASSERT_TRUE(table.insert(test_method(BatchSize), BatchSize));
  const size_t new_capacity = table.capacity();
  EXPECT_GT(new_capacity, capacity);
  for (size_t i = BatchSize + 1; i < BatchSize * 2; ++i) {
    ASSERT_TRUE(table.insert(test_method(i)));
    ASSERT_EQ(new_capacity, table.capacity());
  }
  for (size_t i = 0; i < BatchSize * 2; ++i) {
    ASSERT_TRUE(table.contains(test_method(i)));
  }
}

TEST_VM(G1CodeRootSetTable, tombstones_and_shrinking) {
  G1CodeRootSetTable table;
  constexpr size_t NumMethods = 1000;
  for (size_t i = 0; i < NumMethods; ++i) {
    ASSERT_TRUE(table.insert(test_method(i)));
  }
  const size_t capacity = table.capacity();

  // Removing entries must preserve lookups through their collision chains.
  for (size_t i = 0; i < NumMethods; i += 2) {
    ASSERT_TRUE(remove_code_root(table, test_method(i)));
    ASSERT_FALSE(remove_code_root(table, test_method(i)));
  }
  for (size_t i = 0; i < NumMethods; ++i) {
    ASSERT_EQ(i % 2 != 0, table.contains(test_method(i)));
  }
  for (size_t i = 1; i < NumMethods - 1; i += 2) {
    ASSERT_TRUE(remove_code_root(table, test_method(i)));
  }
  ASSERT_EQ(size_t(1), table.length());
  ASSERT_TRUE(table.insert(test_method(0)));
  EXPECT_LT(table.capacity(), capacity);
  EXPECT_TRUE(table.contains(test_method(NumMethods - 1)));
  EXPECT_TRUE(table.contains(test_method(0)));
}

class VerifyCodeRootSetTable : public NMethodClosure {
  const bool* _expected;
  bool* _seen;
  size_t _length;

public:
  VerifyCodeRootSetTable(const bool* expected, bool* seen, size_t length) :
    _expected(expected), _seen(seen), _length(length) {}

  void do_nmethod(nmethod* method) override {
    size_t index = reinterpret_cast<uintptr_t>(method) / 8 - 1;
    ASSERT_LT(index, _length);
    EXPECT_TRUE(_expected[index]);
    EXPECT_FALSE(_seen[index]);
    _seen[index] = true;
  }
};

TEST_VM(G1CodeRootSetTable, mixed_operations) {
  G1CodeRootSetTable table;
  constexpr size_t NumMethods = 128;
  bool expected[NumMethods] = {};
  size_t length = 0;
  uint32_t random = 42;
  for (size_t operation = 0; operation < 20000; ++operation) {
    random = random * 1664525u + 1013904223u;
    size_t index = (random >> 16) % NumMethods;
    if ((random & 1) != 0) {
      ASSERT_EQ(!expected[index], table.insert(test_method(index)));
      if (!expected[index]) {
        expected[index] = true;
        ++length;
      }
    } else {
      ASSERT_EQ(expected[index], remove_code_root(table, test_method(index)));
      if (expected[index]) {
        expected[index] = false;
        --length;
      }
    }
    ASSERT_EQ(length, table.length());
    if (operation % 100 == 0) {
      bool seen[NumMethods] = {};
      VerifyCodeRootSetTable verify(expected, seen, NumMethods);
      table.reset_table_scanner();
      table.scan_in_parallel(&verify);
      for (size_t i = 0; i < NumMethods; ++i) {
        ASSERT_EQ(expected[i], table.contains(test_method(i)));
        ASSERT_EQ(expected[i], seen[i]);
      }
    }
  }
}

class G1CodeRootSetTableTestWorkers : public AllStatic {
  static WorkerThreads* _workers;

public:
  static constexpr uint MaxWorkers = 4;

  static WorkerThreads* workers() {
    if (_workers == nullptr) {
      _workers = new WorkerThreads("G1 Code Root Table Test Workers", MaxWorkers);
      _workers->initialize_workers();
    }
    return _workers;
  }
};

WorkerThreads* G1CodeRootSetTableTestWorkers::_workers = nullptr;

class G1CodeRootSetTableParallelTask : public WorkerTask {
  class RecordRoots : public NMethodClosure {
    Atomic<uint>* _seen;
    size_t _num_methods;

  public:
    RecordRoots(Atomic<uint>* seen, size_t num_methods) :
      _seen(seen), _num_methods(num_methods) {}

    void do_nmethod(nmethod* method) override {
      size_t index = reinterpret_cast<uintptr_t>(method) / 8 - 1;
      ASSERT_LT(index, _num_methods);
      EXPECT_EQ(0u, _seen[index].fetch_then_add(1u));
    }
  };

  class RemoveEvenRoots {
  public:
    bool operator()(nmethod* method) const {
      size_t index = reinterpret_cast<uintptr_t>(method) / 8 - 1;
      return index % 2 == 0;
    }
  };

  G1CodeRootSetTable* _table;
  Atomic<uint>* _seen;
  const size_t _num_methods;
  const uint _num_workers;
  const bool _remove;
  size_t _removed[G1CodeRootSetTableTestWorkers::MaxWorkers];

public:
  G1CodeRootSetTableParallelTask(G1CodeRootSetTable* table, Atomic<uint>* seen,
                                size_t num_methods, uint num_workers, bool remove) :
    WorkerTask("G1 Code Root Table Parallel Test"),
    _table(table), _seen(seen), _num_methods(num_methods), _num_workers(num_workers),
    _remove(remove), _removed{} {}

  void work(uint worker_id) override {
    if (_remove) {
      RemoveEvenRoots eval;
      _removed[worker_id] = _table->remove_if(eval, worker_id, _num_workers);
    } else {
      RecordRoots closure(_seen, _num_methods);
      _table->scan_in_parallel(&closure);
    }
  }

  size_t removed() const {
    size_t total = 0;
    for (uint i = 0; i < _num_workers; ++i) {
      total += _removed[i];
    }
    return total;
  }
};

TEST_VM(G1CodeRootSetTable, parallel_scanning_and_removal) {
  constexpr size_t MaxMethods = 4097;
  const size_t sizes[] = { 0, 1, 3, 1000, MaxMethods };
  Atomic<uint> seen[MaxMethods];
  WorkerThreads* workers = G1CodeRootSetTableTestWorkers::workers();

  for (size_t num_methods : sizes) {
    for (uint requested = 1; requested <= G1CodeRootSetTableTestWorkers::MaxWorkers; ++requested) {
      uint num_workers = workers->set_active_workers(requested);
      G1CodeRootSetTable table;
      for (size_t i = 0; i < num_methods; ++i) {
        ASSERT_TRUE(table.insert(test_method(i)));
        seen[i].store_relaxed(0);
      }
      table.reset_table_scanner();
      G1CodeRootSetTableParallelTask scan(&table, seen, num_methods, num_workers, false);
      workers->run_task(&scan);
      for (size_t i = 0; i < num_methods; ++i) {
        ASSERT_EQ(1u, seen[i].load_relaxed());
        seen[i].store_relaxed(0);
      }

      G1CodeRootSetTableParallelTask remove(&table, seen, num_methods, num_workers, true);
      workers->run_task(&remove);
      ASSERT_EQ((num_methods + 1) / 2, remove.removed());
      // Workers must leave the shared count untouched until completion.
      ASSERT_EQ(num_methods, table.length());
      table.finish_remove(remove.removed());
      ASSERT_EQ(num_methods / 2, table.length());

      table.reset_table_scanner();
      workers->run_task(&scan);
      for (size_t i = 0; i < num_methods; ++i) {
        ASSERT_EQ(i % 2 != 0, table.contains(test_method(i)));
        ASSERT_EQ(uint(i % 2), seen[i].load_relaxed());
      }
      for (size_t i = 0; i < num_methods; i += 2) {
        ASSERT_TRUE(table.insert(test_method(i)));
      }
      ASSERT_EQ(num_methods, table.length());
    }
  }
}
