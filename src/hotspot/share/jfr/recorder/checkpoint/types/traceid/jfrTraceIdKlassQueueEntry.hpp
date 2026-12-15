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

#ifndef SHARE_JFR_RECORDER_CHECKPOINT_TYPES_TRACEID_JFRTRACEIDKLASSQUEUEENTRY_HPP
#define SHARE_JFR_RECORDER_CHECKPOINT_TYPES_TRACEID_JFRTRACEIDKLASSQUEUEENTRY_HPP

#include "jfr/utilities/jfrTypes.hpp"
#include "oops/compressedKlass.hpp"

// Both entry formats start with this header so the queue can read their flags uniformly.
struct JfrKlassQueueEntryHeader {
  static constexpr unsigned id_bits = 30;
  static constexpr traceid narrow_id_limit = traceid(1) << id_bits;

  mutable u4 unloaded : 1;
  u4 uncompressed : 1;
  u4 id_low : id_bits;

  constexpr JfrKlassQueueEntryHeader(traceid id, bool wide) :
      unloaded(0), uncompressed(wide), id_low(static_cast<u4>(id & (narrow_id_limit - 1))) {}

  constexpr void set_unloaded() const { unloaded = 1; }
};

struct JfrEpochQueueNarrowKlassElement {
  JfrKlassQueueEntryHeader header;
  narrowKlass compressed_klass;

  constexpr JfrEpochQueueNarrowKlassElement(traceid id, narrowKlass klass) :
      header(id, false), compressed_klass(klass) {}

  constexpr traceid id() const { return header.id_low; }
};

struct alignas(traceid) JfrEpochQueueKlassElement {
  JfrKlassQueueEntryHeader header;
  u4 id_high;
  const Klass* klass;

  constexpr JfrEpochQueueKlassElement(traceid id, const Klass* klass) :
      header(id, true), id_high(static_cast<u4>(id >> JfrKlassQueueEntryHeader::id_bits)), klass(klass) {}

  constexpr traceid id() const {
    return (traceid(id_high) << JfrKlassQueueEntryHeader::id_bits) | header.id_low;
  }
};

static_assert(sizeof(JfrKlassQueueEntryHeader) == sizeof(u4));
static_assert(offsetof(JfrEpochQueueNarrowKlassElement, header) == 0);
static_assert(offsetof(JfrEpochQueueKlassElement, header) == 0);
static_assert(sizeof(JfrEpochQueueNarrowKlassElement) == 8);
static_assert(offsetof(JfrEpochQueueKlassElement, klass) == 8);
static_assert(sizeof(void*) != 8 || sizeof(JfrEpochQueueKlassElement) == 16);

#endif // SHARE_JFR_RECORDER_CHECKPOINT_TYPES_TRACEID_JFRTRACEIDKLASSQUEUEENTRY_HPP
