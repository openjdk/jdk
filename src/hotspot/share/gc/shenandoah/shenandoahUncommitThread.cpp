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

#include "gc/shenandoah/shenandoahHeap.inline.hpp"
#include "gc/shenandoah/shenandoahHeapRegion.hpp"
#include "gc/shenandoah/shenandoahUncommitThread.hpp"
#include "logging/log.hpp"
#include "runtime/mutexLocker.hpp"

ShenandoahUncommitThread::ShenandoahUncommitThread(ShenandoahHeap* heap)
  : _heap(heap),
    _uncommit_lock(Mutex::safepoint - 2, "ShenandoahUncommit_lock", true) {
  set_name("ShenUncommit");
  create_and_start();

  // Allow uncommits. This is managed by the control thread during a GC.
  _uncommit_allowed.set();
}

void ShenandoahUncommitThread::run_service() {
  assert(ShenandoahUncommit, "Thread should only run when uncommit is enabled");

  // poll_interval avoids constantly polling regions for shrinking.
  // Polling at 1/10-th of delay balances the cost of polling vs missing the target uncommit delay by a lot.
  const int64_t poll_interval_ms = MAX2<int64_t>(100, ShenandoahUncommitDelay / 10);

  while (true) {
    bool prompt_request;

    {
      MonitorLocker locker(&_uncommit_lock, Mutex::_no_safepoint_check_flag);
      if (should_terminate()) {
        // Already requested termination, exit.
        break;
      }

      locker.wait(poll_interval_ms);

      if (should_terminate()) {
        // Wake up for terminating, exit.
        break;
      }

      if (_uncommit_allowed.is_unset()) {
        // Futile wakeup, go back to sleep.
        continue;
      }

      if (!_heap->is_idle()) {
        // Do not attempt uncommits when GC is active, go back to sleep.
        continue;
      }

      prompt_request = _prompt_request.try_unset();

      _restart.unset();
    }

    double now = os::elapsedTime();
    size_t plan_prompt = 0;
    size_t plan_deferred = 0;
    size_t plan_uncommit = 0;

    // Categorise the regions and figure out if we have any work.
    for (size_t i = 0; i < _heap->num_regions(); i++) {
      ShenandoahHeapRegion* r = _heap->get_region(i);
      if (r->is_empty_committed()) {
        double uncommit_time = r->uncommit_time();
        if (uncommit_time <= now) {
          plan_uncommit++;
        } else if (prompt_request) {
          plan_prompt++;
        } else if (uncommit_time == DBL_MAX) {
          plan_deferred++;
        }
      }
    }

    if (plan_uncommit == 0 && plan_prompt == 0 && plan_deferred == 0) {
      // No work at all, skip the rest.
      continue;
    }

    // Stamp new uncommit targets, if needed.
    // Prefer to uncommit regions from the back, since allocation likely allocates from the forward.
    // Balance the uncommits to avoid large uncommit/commit spikes.
    const double deferred_base_time = now + double(ShenandoahUncommitDelay) / 1000;
    const double prompt_per_region_delay   = double(ShenandoahUncommitDuration) / 1000 / (plan_prompt == 0 ? 1 : plan_prompt);
    const double deferred_per_region_delay = double(ShenandoahUncommitDuration) / 1000 / (plan_deferred == 0 ? 1 : plan_deferred);

    for (size_t i = 0; i < _heap->num_regions(); i++) {
      ShenandoahHeapRegion* r = _heap->get_region(i);
      if (r->is_empty_committed()) {
        double uncommit_time = r->uncommit_time();
        if (uncommit_time <= now) {
          // Do nothing, already planned for uncommit.
        } else if (prompt_request) {
          // Non-matching regions under prompt request get the earliest deadline.
          r->set_uncommit_time(MIN2(uncommit_time, now + plan_prompt * prompt_per_region_delay));
          plan_prompt = (plan_prompt > 0) ? plan_prompt - 1 : 0;
        } else if (uncommit_time == DBL_MAX) {
          // Newly empty regions get the later deadline.
          r->set_uncommit_time(deferred_base_time + plan_deferred * deferred_per_region_delay);
          plan_deferred = (plan_deferred > 0) ? plan_deferred - 1 : 0;
        }
      }
    }

    if (plan_uncommit == 0) {
      // Nothing planned.
      continue;
    }

    if (_heap->committed() <= _heap->min_capacity()) {
      // Do not uncommit below target.
      continue;
    }

    uncommit();
  }
}

void ShenandoahUncommitThread::uncommit() {
  assert(ShenandoahUncommit, "Should be enabled");
  assert(_uncommit_in_progress.is_unset(), "Uncommit should not be in progress");

  double start = os::elapsedTime();

  // Uncommit from the end, allowing the allocation path that takes the regions from
  // the beginning flip the regions back to use. We are not in a hurry to uncommit,
  // otherwise we will just trip through uncommit-commit wastefully.
  size_t uncommitted_count = 0;
  for (size_t i = _heap->num_regions(); i > 0; i--) {
    if (_heap->committed() < _heap->min_capacity() + ShenandoahHeapRegion::region_size_bytes()) {
      // Do not uncommit below the target.
      break;
    }

    ShenandoahHeapRegion* r = _heap->get_region(i - 1);
    if (!r->is_empty_committed()) {
      // Not a candidate, try again.
      continue;
    }

    double now = os::elapsedTime();
    if (r->uncommit_time() > now) {
      // Not a candidate, try again.
      continue;
    }

    // Try to claim progress, gracefully waiting.
    if (!try_set_progress()) {
      // Requested to restart.
      break;
    }

    // Go for uncommit!
    {
      SuspendibleThreadSetJoiner sts_joiner;
      ShenandoahHeapLocker heap_locker(_heap->lock());
      if (r->is_empty_committed() && (r->uncommit_time() <= now)) {
        log_trace(gc)("Uncommitting region %zu", r->index());
        r->make_uncommitted();
        uncommitted_count++;
      }
    }

    // All done, turn the flag down.
    unset_progress();
  }

  double elapsed = os::elapsedTime() - start;

  if (uncommitted_count > 0) {
    _heap->notify_heap_changed();

    log_info(gc)("Concurrent uncommit " PROPERFMT " (%zuM) %.3fms",
                 PROPERFMTARGS(uncommitted_count * ShenandoahHeapRegion::region_size_bytes()),
                 _heap->capacity() / M,
                 elapsed * MILLIUNITS);
  }

  assert(_uncommit_in_progress.is_unset(), "Uncommit should not be in progress");
}

bool ShenandoahUncommitThread::try_set_progress() {
  MonitorLocker locker(&_uncommit_lock, Mutex::_no_safepoint_check_flag);
  assert(_uncommit_in_progress.is_unset(), "Should be unset before checks");

  // Uncommits are disallowed. Wait until allowed again.
  while (_uncommit_allowed.is_unset() && _restart.is_unset()) {
    locker.wait();
  }

  if (_restart.is_set()) {
    // Exit if restart is requested.
    assert(_uncommit_in_progress.is_unset(), "Should remain unset");
    return false;
  }

  // We are good to enable uncommits.
  _uncommit_in_progress.set();
  return true;
}

void ShenandoahUncommitThread::unset_progress() {
  MonitorLocker locker(&_uncommit_lock, Mutex::_no_safepoint_check_flag);
  _uncommit_in_progress.unset();
  locker.notify_all();
}

void ShenandoahUncommitThread::stop_service() {
  MonitorLocker locker(&_uncommit_lock, Mutex::_safepoint_check_flag);
  _uncommit_allowed.unset();
  _restart.set();
  locker.notify_all();
}

void ShenandoahUncommitThread::forbid_uncommit() {
  MonitorLocker locker(&_uncommit_lock, Mutex::_no_safepoint_check_flag);
  _uncommit_allowed.unset();
  locker.notify_all();
  while (_uncommit_in_progress.is_set()) {
    locker.wait();
  }
}

void ShenandoahUncommitThread::allow_uncommit() {
  MonitorLocker locker(&_uncommit_lock, Mutex::_no_safepoint_check_flag);
  _uncommit_allowed.set();
  locker.notify_all();
}

void ShenandoahUncommitThread::request_prompt_uncommit() {
  MonitorLocker locker(&_uncommit_lock, Mutex::_no_safepoint_check_flag);
  if (_prompt_request.try_set()) {
    _restart.set();
    locker.notify_all();
  }
}
