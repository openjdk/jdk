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
 */

#include "gc/g1/g1CodeRootSet.hpp"
#include "memory/iterator.hpp"
#include "runtime/mutexLocker.hpp"
#include "threadHelper.inline.hpp"
#include "unittest.hpp"

static nmethod* code_root(size_t index) {
  // The low bits are reserved for the table entry state.
  return reinterpret_cast<nmethod*>(index * 8);
}

TEST_VM(G1CodeRootSet, g1_code_cache_rem_set) {
  MutexLocker ml(CodeCache_lock, Mutex::_no_safepoint_check_flag);
  G1CodeRootSet root_set;

  ASSERT_TRUE(root_set.length() == 0) << "Code root set must be initially empty "
          "but is not.";

  root_set.add(code_root(1));
  ASSERT_EQ(root_set.length(), (size_t) 1) << "Added exactly one element, but"
          " set contains " << root_set.length() << " elements";

  const size_t num_to_add = 1000;

  for (size_t i = 1; i <= num_to_add; i++) {
    root_set.add(code_root(1));
  }
  ASSERT_EQ(root_set.length(), (size_t) 1)
          << "Duplicate detection should not have increased the set size but "
          << "is " << root_set.length();

  for (size_t i = 2; i <= num_to_add; i++) {
    root_set.add(code_root(i));
  }

  ASSERT_EQ(root_set.length(), num_to_add)
          << "After adding in total " << num_to_add << " distinct code roots, "
          "they need to be in the set, but there are only " << root_set.length();

  root_set.clear();
  ASSERT_EQ(root_set.length(), 0u)
          << "should be empty";
}

TEST_VM(G1CodeRootSet, unallocated_set) {
  MutexLocker ml(CodeCache_lock, Mutex::_no_safepoint_check_flag);
  G1CodeRootSet roots;
  EXPECT_EQ(size_t(0), roots.length());
  EXPECT_FALSE(roots.contains(code_root(1)));
  roots.clear();
  EXPECT_EQ(sizeof(G1CodeRootSet), roots.mem_size());
}

class G1CodeRootSetFirstInsertion : public VM_GTestExecuteAtSafepoint {
  class CountRoots : public NMethodClosure {
  public:
    size_t count = 0;
    void do_nmethod(nmethod*) override { ++count; }
  };

public:
  void doit() override {
    G1CodeRootSet roots;
    GrowableArrayCHeap<G1CodeRootSetTable*, mtGC> deferred;
    roots.bulk_remove_or_defer(&deferred, 1);
    EXPECT_TRUE(deferred.is_empty());
    roots.clean(nullptr);
    roots.reset_table_scanner();
    CountRoots empty;
    roots.nmethods_do(&empty);
    EXPECT_EQ(size_t(0), empty.count);
    EXPECT_EQ(sizeof(G1CodeRootSet), roots.mem_size());

    constexpr size_t BatchSize = 1000;
    roots.add(code_root(1), BatchSize);
    EXPECT_EQ(size_t(1), roots.length());
    EXPECT_GT(roots.mem_size(), sizeof(G1CodeRootSet));
    for (size_t i = 2; i <= BatchSize; ++i) {
      roots.add(code_root(i));
    }

    // Reserving space for another batch must preserve existing entries.
    roots.add(code_root(BatchSize + 1), BatchSize);
    for (size_t i = 1; i <= BatchSize + 1; ++i) {
      EXPECT_TRUE(roots.contains(code_root(i)));
    }
    roots.reset_table_scanner();
    CountRoots populated;
    roots.nmethods_do(&populated);
    EXPECT_EQ(BatchSize + 1, populated.count);

    roots.clear();
    EXPECT_EQ(size_t(0), roots.length());
    roots.add(code_root(1), BatchSize);
    roots.reset_table_scanner();
    CountRoots reused;
    roots.nmethods_do(&reused);
    EXPECT_EQ(size_t(1), reused.count);
  }
};

TEST_VM(G1CodeRootSet, first_insertion_with_batch_size) {
  G1CodeRootSetFirstInsertion op;
  ThreadInVMfromNative invm(JavaThread::current());
  VMThread::execute(&op);
}
