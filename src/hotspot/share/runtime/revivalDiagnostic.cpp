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

#include "runtime/revivalDiagnostic.hpp"
#include "services/diagnosticCommand.hpp"
#include "services/diagnosticFramework.hpp"

bool RevivalDiagnostic::_revived_vm = false;

struct revival_data vm_revival_data;

void* RevivalDiagnostic::process_revival() {
  _revived_vm = true;
#ifdef LINUX
  os::Linux::revive_init(); // Nothing required for Windows.
#elif !defined(_WINDOWS)
  fatal("process_revival not implemented");
#endif
  // A Thread object is needed for our caller to call the dcmd parser.
  DiagnosticThread* t = new DiagnosticThread();

  // Reset current thread:
  int tls_index = ThreadLocalStorage::revive(t);
  t->revive_thread_current();
  Thread* c = Thread::current_or_null(); // Verify TLS
  if (c == nullptr) {
    return nullptr;
  }
  // Reset some VM state and options:
  DisplayVMOutput = 1;
  LogVMOutput = 0;
  NativeMemoryTracking = nullptr;
  UnlockDiagnosticVMOptions = true;
  UsePerfData = false; // PerfData not relevant, also avoid ~VMThreadCPUTimeScope calling os::thread_cpu_time()

  ostream_revive(); // Fix tty
  SafepointSynchronize::set_is_at_safepoint();
  DebuggingContext::force(); // Disable asserts
  Mutex::clear_all_for_revive();

  // Initialize the revival data structure to return:
  memset(&vm_revival_data, 0, sizeof(struct revival_data));
  vm_revival_data.version = REVIVAL_VERSION;
  vm_revival_data.size_this = sizeof(vm_revival_data);

  vm_revival_data.runtime_name = JDK_Version::runtime_name();
  vm_revival_data.runtime_version = JDK_Version::runtime_version();
  vm_revival_data.runtime_vendor_version = JDK_Version::runtime_vendor_version();
  vm_revival_data.jdk_debug_level = VM_Version::printable_jdk_debug_level();

  vm_revival_data.tls_index = tls_index;
  vm_revival_data.initial_time_count = os::initial_time_count();
  vm_revival_data.initial_time_date = os::initial_time_date();
  vm_revival_data.error_time = VMError::error_time();

  vm_revival_data.thread = t;
  vm_revival_data.tty = tty;
  vm_revival_data.parse_and_execute = (void*) &DCmd::parse_and_execute;

  return (void*) &vm_revival_data;
}

void* process_revival() {
  return RevivalDiagnostic::process_revival();
}

