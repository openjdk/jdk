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

#include "jfr/recorder/checkpoint/types/traceid/jfrTraceIdKlassQueueEntry.hpp"
#include "unittest.hpp"

template <typename Entry>
static void check_unloaded(const Entry& entry, traceid id, bool wide) {
  // The iterator discovers the format from the header at the buffer position.
  const JfrKlassQueueEntryHeader* header = reinterpret_cast<const JfrKlassQueueEntryHeader*>(&entry);
  ASSERT_FALSE(header->unloaded);
  ASSERT_EQ(wide, bool(header->uncompressed));
  ASSERT_EQ(id, entry.id());
  header->set_unloaded();
  EXPECT_TRUE(header->unloaded);
  EXPECT_EQ(wide, bool(header->uncompressed));
  EXPECT_EQ(id, entry.id());
}

TEST(JfrKlassQueueEntry, narrow_unloaded_preserves_id) {
  const narrowKlass klass = 0x12345678;
  const traceid ids[] = { 1, 0x15555555, JfrKlassQueueEntryHeader::narrow_id_limit - 1 };
  for (traceid id : ids) {
    JfrEpochQueueNarrowKlassElement entry(id, klass);
    check_unloaded(entry, id, false);
    EXPECT_EQ(klass, entry.compressed_klass);
  }
}

TEST(JfrKlassQueueEntry, wide_unloaded_preserves_id) {
  const traceid limit = JfrKlassQueueEntryHeader::narrow_id_limit;
  const traceid ids[] = { 1, limit, limit + 1, 0xabcde1234567ULL, (traceid(1) << 48) - 1 };
  // The entry only stores the pointer. No live Klass is needed for this test.
  const Klass* klass = reinterpret_cast<const Klass*>(ids);
  for (traceid id : ids) {
    JfrEpochQueueKlassElement entry(id, klass);
    check_unloaded(entry, id, true);
    EXPECT_EQ(klass, entry.klass);
  }
}
