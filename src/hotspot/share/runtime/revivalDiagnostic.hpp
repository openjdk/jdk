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

#ifndef SHARE_RUNTIME_REVIVALDIAGNOSTIC_HPP
#define SHARE_RUNTIME_REVIVALDIAGNOSTIC_HPP

#if defined(LINUX) || defined(_WINDOWS)

#include "runtime/javaThread.hpp"
#include "runtime/thread.hpp"

//
// JVM revival for diagnostics.
//
// jcmd, using the Attach API and a native revivalhelper tool, can "revive" JVM memory from a core file or MiniDump
// in a new process.  JVM code then sees the process image from the time of the crash.
// Some reset work is required to make the JVM usable in this new process, then we can call diagnostics such as the
// native DCmd parser.
//

// One structure to keep in sync with the native revival tool:
#define REVIVAL_VERSION 1
struct revival_data {
  uint64_t version;
  uint64_t size_this;

  const char* runtime_name;
  const char* runtime_version;
  const char* runtime_vendor_version;
  const char* jdk_debug_level;

  uint64_t initial_time_count; // e.g. clock_gettime MONOTONIC (since system boot), ns
  uint64_t initial_time_date;  // e.g. time_t since epoch, seconds
  double error_time; // os::elapsedTime() at first VM error

  void* thread;
  void* tty;
  void* parse_and_execute;
};

/*
 * A Thread object which is acceptable to DCmd operations (being a JavaThread), and that
 * claims to be a VMThread so that VM_Operations simply execute, without requiring the original VMThread.
 *
 * This class has no role in normal live VM operation.
 */
class DiagnosticThread : public JavaThread {
 public:
  DiagnosticThread() { }

  virtual bool is_VM_thread() const              { return true; }
  virtual bool can_call_java() const             { return false; }
};

class RevivalDiagnostic {
 public:
  // Reset JVM ready for use, after being mapped in from a core.
  static void* process_revival();

  // Quick test.
  static bool is_revived() { return _revived_vm; }

 private:
  static bool _revived_vm;

  static void revive_thread_current(Thread* t);
  static void ostream_revive();
  static void clear_mutexes_for_revive();
};

// Plain C entry point.
extern "C" JNIEXPORT void* process_revival();

#else

// For platforms without an implementation:
class RevivalDiagnostic {
 public:
  static bool is_revived() { return false; }
};

#endif  // LINUX || _WINDOWS
#endif  // SHARE_RUNTIME_REVIVALDIAGNOSTIC_HPP
