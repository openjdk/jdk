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
 */

#include "jfr/utilities/jfrAllocation.hpp"
#include "jfr/utilities/jfrRefCountPointer.hpp"
#include "jfr/utilities/jfrTypes.hpp"
#include "memory/padded.hpp"
#include "runtime/atomicAccess.hpp"
#include "runtime/os.hpp"
#include "runtime/semaphore.inline.hpp"
#include "threadHelper.inline.hpp"
#include "unittest.hpp"

namespace {

  // Replace only the sleep in await() so the reader can observe a real wait.
  class WaitObserver {
  public:
    static void naked_short_nanosleep(jlong);
  };

  #define os WaitObserver
  #include "jfr/utilities/jfrVersionSystem.inline.hpp"
  #undef os

  class VersionCommitterThread : public JavaTestThread {
    JfrVersionSystem& _version;
    const void* const _reader_node_address;
    Semaphore& _reader_release_requested;
    Semaphore& _reader_checkout_released;
    int _backoffs = 0;

    void request_reader_release_and_wait() {
      _reader_release_requested.signal();
      _reader_checkout_released.wait_with_safepoint_check(this);
    }

  public:
    VersionCommitterThread(JfrVersionSystem& version,
                           const void* reader_node_address,
                           Semaphore& reader_release_requested,
                           Semaphore& reader_checkout_released,
                           Semaphore& committer_done) : JavaTestThread(&committer_done),
        _version(version),
        _reader_node_address(reader_node_address),
        _reader_release_requested(reader_release_requested),
        _reader_checkout_released(reader_checkout_released) {}

    void backoff() {
      // A second backoff shows that await() found the outstanding checkout again.
      if (++_backoffs == 2) {
        request_reader_release_and_wait();
      }
    }

    void main_run() override {
      JfrVersionSystem::Handle committer_node = _version.get();
      EXPECT_NE(_reader_node_address, &committer_node.operator->());
      committer_node->checkout();
      // After unlinking a list node, a remover would commit the new version here.
      // Both threads checked out version 1. commit() advances to version 2 and
      // clears the committer's checkout. It must wait for the reader to release its version-1 checkout.
      committer_node->commit();
      if (_backoffs < 2) {
        // An early return must wake the reader too, so the test can fail.
        request_reader_release_and_wait();
      }
      ASSERT_EQ(2, _backoffs) << "Expected two waits for the reader's version-1 checkout";

      // The committer still owns its checkout node. Only the reader's node is free.
      JfrVersionSystem::Handle reused_node = _version.get();
      ASSERT_EQ(_reader_node_address, &reused_node.operator->());
      reused_node->checkout();
      reused_node->commit();
    }
  };

  void WaitObserver::naked_short_nanosleep(jlong) {
    static_cast<VersionCommitterThread*>(JavaThread::current())->backoff();
  }

  TEST_VM(JfrVersionSystem, wait_for_checkout_and_reuse_node) {
    JfrVersionSystem version;
    Semaphore reader_release_requested;
    Semaphore reader_checkout_released;
    Semaphore committer_done;
    {
      JfrVersionSystem::Handle reader_node = version.get();
      reader_node->checkout();
      VersionCommitterThread* committer_thread = new VersionCommitterThread(version,
                                                                            &reader_node.operator->(),
                                                                            reader_release_requested,
                                                                            reader_checkout_released,
                                                                            committer_done);
      startTestThread(committer_thread, "VersionCommitterThread");
      reader_release_requested.wait();
    } // The reader releases its version-1 checkout when reader_node goes out of scope.
    reader_checkout_released.signal();
    committer_done.wait();
  }

} // namespace
