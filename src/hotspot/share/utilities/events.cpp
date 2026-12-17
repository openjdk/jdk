/*
 * Copyright (c) 1997, 2026, Oracle and/or its affiliates. All rights reserved.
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

#include "gc/shared/gc_globals.hpp"
#include "memory/allocation.inline.hpp"
#include "oops/instanceKlass.hpp"
#include "oops/oop.inline.hpp"
#include "oops/symbol.hpp"
#include "runtime/atomic.hpp"
#include "runtime/javaThread.hpp"
#include "runtime/mutexLocker.hpp"
#include "runtime/os.hpp"
#include "runtime/osThread.hpp"
#include "runtime/timer.hpp"
#include "utilities/events.hpp"

static Atomic<EventLog*> event_logs_list{};

StringEventLog* Events::_messages = nullptr;
StringEventLog* Events::_memprotect_messages = nullptr;
StringEventLog* Events::_nmethod_flush_messages = nullptr;
StringEventLog* Events::_vm_operations = nullptr;
StringEventLog* Events::_zgc_phase_switch = nullptr;
ExceptionsEventLog* Events::_exceptions = nullptr;
StringEventLog* Events::_redefinitions = nullptr;
UnloadingEventLog* Events::_class_unloading = nullptr;
StringEventLog* Events::_class_loading = nullptr;
StringEventLog* Events::_deopt_messages = nullptr;
StringEventLog* Events::_dll_messages = nullptr;

EventLog::EventLog() {
  // This is normally done during bootstrap when we're only single threaded,
  // but use lock free add because there are some events that are created later.
  EventLog* old_head;
  do {
    old_head = event_logs_list.load_relaxed();
    _next = old_head;
  } while (!event_logs_list.compare_set(old_head, this));
}

// For each registered event logger, print out the current contents of
// the buffer.
void Events::print_all(outputStream* out, int max) {
  EventLog* log = event_logs_list.load_relaxed();
  while (log != nullptr) {
    log->print_log_on(out, max);
    log = log->next();
  }
}

// Print a single event log specified by name.
void Events::print_one(outputStream* out, const char* log_name, int max) {
  EventLog* log = event_logs_list.load_relaxed();
  int num_printed = 0;
  while (log != nullptr) {
    if (log->matches_name_or_handle(log_name)) {
      log->print_log_on(out, max);
      num_printed ++;
    }
    log = log->next();
  }
  // Write a short error note if no name matched.
  if (num_printed == 0) {
    out->print_cr("The name \"%s\" did not match any known event log. "
                  "Valid event log names are:", log_name);
    EventLog* log = event_logs_list.load_relaxed();
    while (log != nullptr) {
      log->print_names(out);
      out->cr();
      log = log->next();
    }
  }
}


void Events::print() {
  print_all(tty);
}

void Events::init() {
  if (LogEvents) {
    _messages = new StringEventLog("Events", "events");
    _nmethod_flush_messages = new StringEventLog("Nmethod flushes", "nmethodflushes");
    _memprotect_messages = new StringEventLog("Memory protections", "memprotects");
    _vm_operations = new StringEventLog("VM Operations", "vmops");
    if (UseZGC) {
      _zgc_phase_switch = new StringEventLog("ZGC Phase Switch", "zgcps");
    }
    _exceptions = new ExceptionsEventLog("Internal exceptions", "exc");
    _redefinitions = new StringEventLog("Classes redefined", "redef");
    _class_unloading = new UnloadingEventLog("Classes unloaded", "unload");
    _class_loading = new StringEventLog("Classes loaded", "load");
    _deopt_messages = new StringEventLog("Deoptimization events", "deopt");
    _dll_messages = new StringEventLog("Dll operation events", "dll");
  }
}

void eventlog_init() {
  Events::init();
}

///////////////////////////////////////////////////////////////////////////
// EventMark

EventMarkBase::EventMarkBase(EventLogFunction log_function) :
    _log_function(log_function),
    _buffer() {}

void EventMarkBase::log_start(const char* format, va_list argp) {
  // Save a copy of begin message and log it.
  _buffer.printv(format, argp);
  _log_function(nullptr, "%s", _buffer.buffer());
}

void EventMarkBase::log_end() {
  // Append " done" to the begin message and log it
  _buffer.append(" done");
  _log_function(nullptr, "%s", _buffer.buffer());
}

void UnloadingEventLog::log(Thread* thread, InstanceKlass* ik) {
  if (!should_log()) return;

  double timestamp = fetch_timestamp();
  // Unloading events are single threaded.
  int index = compute_log_index();
  _records[index].thread = thread;
  _records[index].timestamp = timestamp;
  stringStream st(_records[index].data.buffer(),
                  _records[index].data.size());
  st.print("Unloading class " PTR_FORMAT " ", p2i(ik));
  ik->name()->print_value_on(&st);
}

// The strings cut below are in modified UTF-8, where a character takes 1, 2, 3
// or 6 bytes, the latter being a surrogate pair made of two 3 byte sequences.
// A string can be cut at pos if that is neither inside a sequence nor between
// the two halves of a surrogate pair.
static bool is_utf8_boundary(const char* str, size_t pos, size_t len) {
  if (pos == 0 || pos >= len) {
    return true;
  }
  const unsigned char* s = (const unsigned char*)str;
  if ((s[pos] & 0xC0) == 0x80) {
    return false;
  }
  if (pos >= 3 && pos + 1 < len &&
      s[pos] == 0xED && (s[pos + 1] & 0xF0) == 0xB0 &&
      s[pos - 3] == 0xED && (s[pos - 2] & 0xF0) == 0xA0) {
    return false;
  }
  return true;
}

// The last position not after pos where str can be cut, to end a kept part.
static size_t utf8_boundary_before(const char* str, size_t pos, size_t len) {
  while (!is_utf8_boundary(str, pos, len)) {
    pos--;
  }
  return pos;
}

// The first position not before pos where str can be cut, to start a kept part.
static size_t utf8_boundary_after(const char* str, size_t pos, size_t len) {
  while (!is_utf8_boundary(str, pos, len)) {
    pos++;
  }
  return pos;
}

void ExceptionsEventLog::log(Thread* thread, Handle h_exception,
                             const char* message, const char* file, int line,
                             int message_length_limit) {
  if (!should_log()) return;

  double timestamp = fetch_timestamp();
  MutexLocker ml(&_mutex, Mutex::_no_safepoint_check_flag);
  int index = compute_log_index();
  _records[index].thread = thread;
  _records[index].timestamp = timestamp;
  stringStream st(_records[index].data.buffer(),
                  _records[index].data.size());

  // A record is laid out as
  //   Exception <a 'NAME'{ADDR}: MESSAGE> (ADDR) \nthrown [FILE, line LINE]
  // and has to fit a fixed size buffer, while NAME, MESSAGE and FILE have no
  // upper bound. NAME and FILE are capped first, which bounds everything but
  // MESSAGE, and MESSAGE then gets what is left. The caps are well above usual
  // class names and source file names, and low enough to leave room for
  // MESSAGE. With 18 bytes for ADDR and at most 11 for LINE:
  //   "Exception <a '..." NAME "'{" ADDR "}"            17 + 128 + 21 = 166
  //   ": "                                                              2
  //   "> (" ADDR ") \nthrown [" FILE ", line " LINE "]"  32 + 160 + 19 = 211
  // which is 379 of the 511 bytes of a record, so MESSAGE gets at least 132
  // and the trailer, which starts at "> (", always fits its buffer below.
  // Wherever a string is cut, it is cut at a character boundary and so may be
  // a few bytes shorter than its cap.
  static const size_t max_name_len = 128;
  static const size_t max_file_len = 160;

  // If FILE is too long drop its directories, and if that is still not enough
  // keep only its end, so that LINE is never cut off.
  size_t file_len = strlen(file);
  if (file_len > max_file_len) {
    const char* last_separator = strrchr(file, os::file_separator()[0]);
    if (last_separator != nullptr) {
      file = last_separator + 1;
      file_len = strlen(file);
    }
    if (file_len > max_file_len) {
      file += utf8_boundary_after(file, file_len - max_file_len, file_len);
    }
  }
  char trailer[256];
  int printed = jio_snprintf(trailer, sizeof(trailer),
                             "> (" PTR_FORMAT ") \n"
                             "thrown [%s, line %d]",
                             p2i(h_exception()), file, line);
  assert(printed > 0, "the trailer is bounded and must fit");
  const size_t trailer_len = printed > 0 ? printed : strlen(trailer);

  // NAME is printed as oopDesc::print_value_on does, except that if it is too
  // long only its end is kept, as that is where the class name proper is.
  st.print_raw("Exception <");
  Symbol* name = h_exception->klass()->name();
  size_t name_len = name->utf8_length();
  if (name_len <= max_name_len) {
    h_exception->print_value_on(&st);
  } else {
    const char* base = (const char*)name->base();
    size_t start = utf8_boundary_after(base, name_len - max_name_len, name_len);
    st.print_raw("a '...");
    st.write(base + start, name_len - start);
    st.print_raw("'");
    h_exception->print_address_on(&st);
  }

  if (message != nullptr) {
    st.print_raw(": ");
    // st.size() is what has been written so far, that is the prefix and the
    // separator above. One byte of the buffer is kept for the terminating NUL.
    const size_t capacity = _records[index].data.size() - 1;
    const size_t used = st.size() + trailer_len;
    const size_t available = capacity > used ? capacity - used : 0;
    const size_t full_len = strlen(message);
    size_t len = full_len;
    if (message_length_limit > 0 && len > (size_t)message_length_limit) {
      len = utf8_boundary_before(message, message_length_limit, full_len);
    }
    if (len <= available) {
      st.write(message, len);
    } else {
      // MESSAGE does not fit: keep its start and its end and replace the
      // middle by a marker. The marker is first sized with len, the largest
      // count it can show, so the final one is never longer. If there is no
      // room even for the marker, MESSAGE is left out.
      char marker[64];
      jio_snprintf(marker, sizeof(marker), " ... (%zu characters omitted) ... ", len);
      size_t marker_len = strlen(marker);
      if (available >= marker_len) {
        size_t half = (available - marker_len) / 2;
        size_t head_len = utf8_boundary_before(message, half, len);
        size_t tail_start = utf8_boundary_after(message, len - half, len);
        jio_snprintf(marker, sizeof(marker), " ... (%zu characters omitted) ... ", tail_start - head_len);
        st.write(message, head_len);
        st.print_raw(marker);
        st.write(message + tail_start, len - tail_start);
      }
    }
  }
  st.print_raw(trailer);
}
