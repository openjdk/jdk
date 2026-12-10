/*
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

#ifndef SHARE_GC_SHENANDOAH_SHENANDOAHUNCOMMITTHREAD_HPP
#define SHARE_GC_SHENANDOAH_SHENANDOAHUNCOMMITTHREAD_HPP

#include "gc/shared/concurrentGCThread.hpp"

class ShenandoahHeap;

class ShenandoahUncommitThread : public ConcurrentGCThread {
  ShenandoahHeap* const _heap;

  // Indicates that something that requires prompt action happened
  ShenandoahSharedFlag _prompt_request;

  // Indicates whether it is safe to uncommit regions
  ShenandoahSharedFlag _uncommit_allowed;

  // Indicates that regions are being actively uncommitted
  ShenandoahSharedFlag _uncommit_in_progress;

  // Indicates that current stride needs to be terminated
  ShenandoahSharedFlag _terminated;

  // Number of GCs that happened
  Atomic<size_t> _gcs_happened;

  // Number of GCs that uncommitter had reacted to
  Atomic<size_t> _gcs_processed;

  // This lock is used to coordinate allowing or forbidding regions to be uncommitted
  Monitor _uncommit_lock;

  // Perform the work of uncommitting empty regions
  void uncommit();

  // Try to set progress, potentially stalling until uncommits are allowed
  bool try_set_progress();

  // Unset progress
  void unset_progress();

public:
  explicit ShenandoahUncommitThread(ShenandoahHeap* heap);

  // Permanent thread, no cleanup
  ~ShenandoahUncommitThread() override { ShouldNotReachHere(); }

  // Periodically check for regions to uncommit
  void run_service() override;

  // Wait for uncommit operations to stop, returns immediately if uncommit thread is idle
  void on_gc_cycle_start();

  // Allows uncommit operations to happen, does not block
  void on_gc_cycle_end(bool prompt);

  // Notify that heap have changed and need re-evaluation
  void on_heap_change();

  // True if uncommit is in progress
  bool is_uncommit_in_progress() const {
    return _uncommit_in_progress.is_set();
  }
protected:
  // Interrupt and stop this thread
  void stop_service() override;
};


#endif // SHARE_GC_SHENANDOAH_SHENANDOAHUNCOMMITTHREAD_HPP
