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

#include "memory/universe.hpp"
#include "runtime/handles.inline.hpp"
#include "runtime/interfaceSupport.inline.hpp"
#include "runtime/javaThread.hpp"
#include "runtime/os.hpp"
#include "utilities/events.hpp"
#include "utilities/ostream.hpp"
#include "unittest.hpp"

static void log_exception_and_expect(const char* file, int line, const char* expected) {
  JavaThread* thread = JavaThread::current();
  ThreadInVMfromNative invm(thread);
  HandleMark hm(thread);
  Handle exception(thread, Universe::out_of_memory_error_java_heap());
  Events::log_exception(thread, exception, "message", file, line);
  stringStream ss;
  Events::print_one(&ss, "exc");
  EXPECT_TRUE(strstr(ss.base(), expected) != nullptr) << ss.base();
}

TEST_VM(Events, exception_file_fits) {
  if (!LogEvents) {
    return;
  }
  stringStream file;
  file.print("%sdir%sfitsfile.cpp", os::file_separator(), os::file_separator());
  stringStream expected;
  expected.print("thrown [%s, line 41]", file.base());
  log_exception_and_expect(file.base(), 41, expected.base());
}

TEST_VM(Events, exception_long_path) {
  if (!LogEvents) {
    return;
  }
  stringStream file;
  file.print_raw(os::file_separator());
  for (int i = 0; i < 300; i++) {
    file.print_raw("d");
  }
  file.print("%slongpathfile.cpp", os::file_separator());
  log_exception_and_expect(file.base(), 42, "thrown [longpathfile.cpp, line 42]");
}

TEST_VM(Events, exception_long_file_name) {
  if (!LogEvents) {
    return;
  }
  const size_t kept = 160;
  stringStream file;
  file.print("%sdir%s", os::file_separator(), os::file_separator());
  for (int i = 0; i < 300; i++) {
    file.print_raw("f");
  }
  file.print_raw("tail.cpp");
  stringStream expected;
  expected.print("thrown [%s, line 43]", file.base() + file.size() - kept);
  log_exception_and_expect(file.base(), 43, expected.base());
}
