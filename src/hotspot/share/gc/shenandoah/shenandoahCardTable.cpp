/*
 * Copyright (c) 2025, 2026, Oracle and/or its affiliates. All rights reserved.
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

#include "gc/shenandoah/shenandoahCardTable.hpp"
#include "gc/shenandoah/shenandoahHeap.inline.hpp"
#include "gc/shenandoah/shenandoahHeapRegion.hpp"
#include "gc/shenandoah/shenandoahUtils.hpp"
#include "memory/memoryReserver.hpp"
#include "memory/reservedSpace.hpp"
#include "nmt/memTracker.hpp"
#include "runtime/init.hpp"
#include "utilities/align.hpp"
#include "utilities/powerOfTwo.hpp"

#include <string.h>

void ShenandoahCardTable::initialize() {
  size_t num_cards = cards_required(_whole_heap.word_size());

  // each card takes 1 byte; + 1 for the guard card
  size_t num_bytes = num_cards + 1;
  const size_t granularity = os::vm_allocation_granularity();
  _byte_map_size = align_up(num_bytes, MAX2(_page_size, granularity));

  HeapWord* low_bound  = _whole_heap.start();
  HeapWord* high_bound = _whole_heap.end();

  // ReservedSpace constructor would assert rs_align >= os::vm_page_size().
  const size_t rs_align = MAX2(_page_size, granularity);

  ReservedSpace write_space = MemoryReserver::reserve(_byte_map_size, rs_align, _page_size, mtGC);

  size_t card_table_bytes_per_region = ShenandoahHeapRegion::region_size_bytes() / card_size();

  guarantee(card_table_bytes_per_region != 0, "Card table bytes per region should not be zero");
  guarantee(is_power_of_2(card_table_bytes_per_region),
            "Card table bytes per region should be power of two: %zu", card_table_bytes_per_region);

  if (card_table_bytes_per_region >= _page_size) {
    _regions_per_slice = 1;
    _bytes_per_slice = card_table_bytes_per_region;
  } else {
    _regions_per_slice = _page_size / card_table_bytes_per_region;
    _bytes_per_slice = _page_size;
  }

  guarantee(_regions_per_slice >= 1, "Should have at least one region per slice: %zu", _regions_per_slice);
  guarantee((_bytes_per_slice % _page_size) == 0,
            "Card table slices should be page-granular: bps = %zu, page size = %zu",
            _bytes_per_slice, _page_size);

  initialize(write_space);

  // The assembler store_check code will do an unsigned shift of the oop,
  // then add it to _byte_map_base, i.e.
  //
  //   _byte_map = _byte_map_base + (uintptr_t(low_bound) >> card_shift)
  _byte_map = (CardValue*) write_space.base();
  _byte_map_base = _byte_map - (uintptr_t(low_bound) >> _card_shift);
  assert(byte_for(low_bound) == &_byte_map[0], "Checking start of map");
  assert(byte_for(high_bound-1) <= &_byte_map[last_valid_index()], "Checking end of map");

  _write_byte_map = _byte_map;
  _write_byte_map_base = _byte_map_base;

  ReservedSpace read_space = MemoryReserver::reserve(_byte_map_size, rs_align, _page_size, mtGC);
  initialize(read_space);

  _read_byte_map = (CardValue*) read_space.base();
  _read_byte_map_base = _read_byte_map - (uintptr_t(low_bound) >> card_shift());
  assert(read_byte_for(low_bound) == &_read_byte_map[0], "Checking start of map");
  assert(read_byte_for(high_bound-1) <= &_read_byte_map[last_valid_index()], "Checking end of map");

  _covered[0] = _whole_heap;

  log_trace(gc, barrier)("ShenandoahCardTable::ShenandoahCardTable:");
  log_trace(gc, barrier)("    &_write_byte_map[0]: " INTPTR_FORMAT "  &_write_byte_map[_last_valid_index]: " INTPTR_FORMAT,
                         p2i(&_write_byte_map[0]), p2i(&_write_byte_map[last_valid_index()]));
  log_trace(gc, barrier)("    _write_byte_map_base: " INTPTR_FORMAT, p2i(_write_byte_map_base));
  log_trace(gc, barrier)("    &_read_byte_map[0]: " INTPTR_FORMAT "  &_read_byte_map[_last_valid_index]: " INTPTR_FORMAT,
                  p2i(&_read_byte_map[0]), p2i(&_read_byte_map[last_valid_index()]));
  log_trace(gc, barrier)("    _read_byte_map_base: " INTPTR_FORMAT, p2i(_read_byte_map_base));
}

void ShenandoahCardTable::initialize(const ReservedSpace& card_table) {
  if (!card_table.is_reserved()) {
    vm_exit_during_initialization("Could not reserve enough space for the card marking array");
  }

  size_t card_table_init_commit = ShenandoahHeap::heap()->initial_capacity() / card_size();
  card_table_init_commit = align_up(card_table_init_commit, _bytes_per_slice);
  card_table_init_commit = MIN2(_byte_map_size, card_table_init_commit);

  MemTracker::record_virtual_memory_tag(card_table, mtGC);

  os::trace_page_sizes("Card Table", _byte_map_size, _byte_map_size,
                       card_table.base(), card_table.size(), _page_size);
  os::commit_memory_or_exit(card_table.base(), card_table_init_commit, card_table.alignment(), false,
                            "Cannot commit memory for card table");
}

bool ShenandoahCardTable::is_in_young(const void* obj) const {
  return ShenandoahHeap::heap()->is_in_young(obj);
}

CardTable::CardValue* ShenandoahCardTable::read_byte_for(const void* p) {
    CardValue* result = &_read_byte_map_base[uintptr_t(p) >> _card_shift];
    assert(result >= _read_byte_map && result < _read_byte_map + _byte_map_size,
           "out of bounds accessor for card marking array");
    return result;
}

size_t ShenandoahCardTable::last_valid_index() {
  return CardTable::last_valid_index();
}

void ShenandoahCardTable::clean_card_range(CardValue* start, const size_t count) {
  memset(start, CardTable::clean_card_val(), count);
}

void ShenandoahCardTable::commit_slice(const size_t slice_start_index) {
  CardValue* read_bp = &(_read_byte_map)[slice_start_index];
  CardValue* write_bp = &(_write_byte_map)[slice_start_index];
  os::commit_memory_or_exit((char*) read_bp, _bytes_per_slice, false, "Unable to commit card table slice for read table");
  os::commit_memory_or_exit((char*) write_bp, _bytes_per_slice, false, "Unable to commit card table slice for write table");
}

void ShenandoahCardTable::uncommit_slice(const size_t slice_start_index) {
  CardValue* read_bp = &(_read_byte_map)[slice_start_index];
  CardValue* write_bp = &(_write_byte_map)[slice_start_index];
  os::uncommit_memory((char*) read_bp, _bytes_per_slice);
  os::uncommit_memory((char*) write_bp, _bytes_per_slice);
}
