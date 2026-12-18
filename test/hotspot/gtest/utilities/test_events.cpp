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
#include "utilities/utf8.hpp"
#include "unittest.hpp"

static void log_exception(stringStream* out, const char* message, const char* file, int line) {
  JavaThread* thread = JavaThread::current();
  ThreadInVMfromNative invm(thread);
  HandleMark hm(thread);
  Handle exception(thread, Universe::out_of_memory_error_java_heap());
  Events::log_exception(thread, exception, message, file, line);
  Events::print_one(out, "exc");
  EXPECT_TRUE(UTF8::is_legal_utf8((const unsigned char*)out->base(), out->size(), true)) << out->base();
}

static const char* last_occurrence(const char* str, const char* what) {
  const char* last = nullptr;
  for (const char* p = strstr(str, what); p != nullptr; p = strstr(p + 1, what)) {
    last = p;
  }
  return last;
}

static void repeat(stringStream* st, const char* str, size_t count) {
  for (size_t i = 0; i < count; i++) {
    st->print_raw(str);
  }
}

static void expect_file(const char* file, int line, const char* expected_file) {
  stringStream out;
  log_exception(&out, "message", file, line);
  stringStream expected;
  expected.print("thrown [%s, line %d]", expected_file, line);
  EXPECT_TRUE(strstr(out.base(), expected.base()) != nullptr) << out.base();
}

TEST_VM(Events, exception_file) {
  if (!LogEvents) {
    return;
  }
  const char* sep = os::file_separator();

  stringStream fits;
  fits.print("%sdir%sfits.cpp", sep, sep);
  expect_file(fits.base(), 41, fits.base());

  stringStream long_path;
  long_path.print_raw(sep);
  repeat(&long_path, "d", 300);
  long_path.print("%slongpath.cpp", sep);
  expect_file(long_path.base(), 42, "longpath.cpp");

  stringStream long_name;
  long_name.print("%sdir%s", sep, sep);
  repeat(&long_name, "f", 300);
  long_name.print_raw("tail.cpp");
  expect_file(long_name.base(), 43, long_name.base() + long_name.size() - 160);
}

TEST_VM(Events, exception_file_utf8) {
  if (!LogEvents) {
    return;
  }
  const char* euro = "\xE2\x82\xAC";
  for (size_t shift = 0; shift < strlen(euro); shift++) {
    stringStream file;
    repeat(&file, euro, 100);
    repeat(&file, "x", shift);
    file.print_raw(".cpp");
    stringStream out;
    log_exception(&out, "message", file.base(), 44);
    const char* thrown = last_occurrence(out.base(), "thrown [");
    ASSERT_TRUE(thrown != nullptr) << out.base();
    thrown += strlen("thrown [");
    EXPECT_EQ(strncmp(thrown, euro, strlen(euro)), 0) << "shift " << shift << ": " << out.base();
    EXPECT_TRUE(strstr(thrown, ".cpp, line 44]") != nullptr) << out.base();
  }
}

static void expect_elided_message(const char* unit, const char* head_end, const char* tail_start) {
  const char* marker_end = " characters omitted) ... ";
  for (size_t shift = 0; shift < strlen(unit); shift++) {
    stringStream message;
    repeat(&message, "a", shift);
    repeat(&message, unit, 400);
    stringStream out;
    log_exception(&out, message.base(), "file.cpp", 45);
    const char* marker = last_occurrence(out.base(), " ... (");
    ASSERT_TRUE(marker != nullptr) << out.base();
    const char* tail = strstr(marker, marker_end);
    ASSERT_TRUE(tail != nullptr) << out.base();
    tail += strlen(marker_end);
    EXPECT_EQ(strncmp(marker - strlen(head_end), head_end, strlen(head_end)), 0) << "shift " << shift << ": " << out.base();
    EXPECT_EQ(strncmp(tail, tail_start, strlen(tail_start)), 0) << "shift " << shift << ": " << out.base();
    EXPECT_TRUE(strstr(tail, "thrown [file.cpp, line 45]") != nullptr) << out.base();
  }
}

TEST_VM(Events, exception_message_utf8) {
  if (!LogEvents) {
    return;
  }
  expect_elided_message("\xE2\x82\xAC", "\xE2\x82\xAC", "\xE2\x82\xAC");
  expect_elided_message("\xED\xA0\x80\xED\xB0\x80", "\xED\xB0\x80", "\xED\xA0\x80");
}
