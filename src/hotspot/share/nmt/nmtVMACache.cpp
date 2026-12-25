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

#include "nmt/memTracker.hpp"
#include "nmt/nmtVMACache.hpp"
#include "utilities/bitMap.inline.hpp"
#include "utilities/globalDefinitions.hpp"
#include "utilities/permitForbiddenFunctions.hpp"

CachedNMTInformation::~CachedNMTInformation() {
  permit_forbidden_function::free(_ranges);
  permit_forbidden_function::free(_mem_tags);
}

bool CachedNMTInformation::add(const void* from, const void* to, MemTag mem_tag) {
  // We rely on NMT regions being sorted by base
  assert(_count == 0 || (from >= _ranges[_count - 1].to), "NMT regions unordered?");
  // we can just fold two regions if they are adjacent and have the same mem_tag.
  if (_count > 0 && from == _ranges[_count - 1].to && mem_tag == _mem_tags[_count - 1]) {
    _ranges[_count - 1].to = to;
    return true;
  }
  if (_count == _capacity) {
    // Enlarge if needed
    const size_t new_capacity = MAX2((size_t)4096, 2 * _capacity);
    // Unfortunately, we need to allocate manually, raw, since we must prevent NMT deadlocks.
    _ranges = (Range*)permit_forbidden_function::realloc(_ranges, new_capacity * sizeof(Range));
    _mem_tags = (MemTag*)permit_forbidden_function::realloc(_mem_tags, new_capacity * sizeof(MemTag));
    if (_ranges == nullptr || _mem_tags == nullptr) {
      // In case of OOM lets make no fuss. Just return.
      return false;
    }
    _capacity = new_capacity;
  }
  assert(_capacity > _count, "Sanity");
  _ranges[_count] = Range { from, to };
  _mem_tags[_count] = mem_tag;
  _count++;
  return true;
}

void CachedNMTInformation::lookup(const void* from, const void* to, ResourceBitMap& bm) const {
  assert(from <= to, "Sanity");
  visit_intersections(from, to, [&](const void*, const void*, MemTag tag) {
    bm.set_bit((BitMap::idx_t)tag);
  });
}

bool CachedNMTInformation::do_allocation_site(const VirtualMemoryRegion* rgn) {
  // Cancel iteration if we run out of memory (add returns false);
  return add(rgn->base(), rgn->end(), rgn->mem_tag());
}

bool CachedNMTInformation::fill_from_nmt() {
  return MemTracker::walk_virtual_memory(this);
}
