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

#include "classfile/vmClasses.hpp"
#include "jfr/recorder/checkpoint/types/traceid/jfrTraceIdKlassQueue.hpp"
#include "jfr/recorder/checkpoint/types/traceid/jfrTraceIdKlassQueueEntry.hpp"
#include "jfr/recorder/storage/jfrStorageUtils.inline.hpp"
#include "oops/compressedKlass.inline.hpp"
#include "oops/instanceKlass.hpp"
#include "runtime/interfaceSupport.inline.hpp"
#include "runtime/mutexLocker.hpp"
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

#if INCLUDE_CLASS_SPACE
namespace {
  static Klass* visited_klasses[3];
  static size_t visited_count;

  static void record_visited_klass(Klass* klass) {
    ASSERT_LT(visited_count, ARRAY_SIZE(visited_klasses));
    visited_klasses[visited_count++] = klass;
  }

  class KlassQueueIterator {
    JfrEpochQueueKlassPolicy<JfrBuffer> _policy;
    KlassFunctor _callback;

   public:
    typedef JfrBuffer Type;

    explicit KlassQueueIterator(klass_callback callback) : _callback(callback) {}

    size_t operator()(const u1* pos, bool previous_epoch) {
      return _policy(pos, _callback, previous_epoch);
    }
  };
}

TEST_VM(JfrKlassQueueEntry, iterate_mixed_entries) {
  const traceid limit = JfrKlassQueueEntryHeader::narrow_id_limit;
  const size_t narrow = sizeof(JfrEpochQueueNarrowKlassElement);
  const size_t wide = sizeof(JfrEpochQueueKlassElement);
  const size_t size = narrow + wide + narrow;
  alignas(JfrBuffer) u1 storage[sizeof(JfrBuffer) + size];
  JfrBuffer* const buffer = new (storage) JfrBuffer();
  buffer->initialize(sizeof(JfrBuffer), size);

  // Use synthetic IDs at the format boundary without changing any live Klass.
  ThreadInVMfromNative transition(JavaThread::current());
  Klass* const first = vmClasses::Object_klass();
  Klass* const second = vmClasses::Class_klass();
  Klass* const third = vmClasses::String_klass();
  new (buffer->pos()) JfrEpochQueueNarrowKlassElement(limit - 1, CompressedKlassPointers::encode(first));
  buffer->set_pos(narrow);
  JfrEpochQueueKlassElement* const middle = new (buffer->pos()) JfrEpochQueueKlassElement(limit, second);
  buffer->set_pos(wide);
  new (buffer->pos()) JfrEpochQueueNarrowKlassElement(1, CompressedKlassPointers::encode(third));
  buffer->set_pos(narrow);

  visited_count = 0;
  KlassQueueIterator iterator(record_visited_klass);

  MutexLocker lock(ClassLoaderDataGraph_lock);
  EpochDispatchOp<KlassQueueIterator> current(iterator, false /* previous_epoch */);
  ASSERT_TRUE(current.process(buffer));
  ASSERT_EQ(3u, current.elements());
  ASSERT_EQ(buffer->end(), buffer->top());
  ASSERT_EQ(3u, visited_count);
  EXPECT_EQ(first, visited_klasses[0]);
  EXPECT_EQ(second, visited_klasses[1]);
  EXPECT_EQ(third, visited_klasses[2]);

  // The closing walk starts at the beginning and must step over the entire unloaded entry.
  middle->header.set_unloaded();
  visited_count = 0;
  EpochDispatchOp<KlassQueueIterator> closing(iterator, true /* previous_epoch */);
  ASSERT_TRUE(closing.process(buffer));
  ASSERT_EQ(3u, closing.elements());
  ASSERT_EQ(2u, visited_count);
  EXPECT_EQ(first, visited_klasses[0]);
  EXPECT_EQ(third, visited_klasses[1]);
  EXPECT_EQ(limit, middle->id());
}
#endif // INCLUDE_CLASS_SPACE
