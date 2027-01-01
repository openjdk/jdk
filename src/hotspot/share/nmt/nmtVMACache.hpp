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

#ifndef SHARE_NMT_NMTVMACACHE_HPP
#define SHARE_NMT_NMTVMACACHE_HPP

#include "nmt/memTag.hpp"
#include "nmt/virtualMemoryTracker.hpp"
#include "utilities/globalDefinitions.hpp"
class ResourceBitMap;

/// NMT virtual memory

inline bool range_intersects(const void* from1, const void* to1, const void* from2, const void* to2) {
  return MAX2(from1, from2) < MIN2(to1, to2);
}

// A Cache that correlates range with MemTag, optimized to be iterated quickly
// (cache friendly).
class CachedNMTInformation : public VirtualMemoryWalker {
  struct Range { const void* from; const void* to; };
  // We keep ranges apart from flags since that prevents the padding a combined
  // structure would have, and it allows for faster iteration of ranges since more
  // of them fit into a cache line.
  Range* _ranges;
  MemTag* _mem_tags;
  size_t _count, _capacity;
  mutable size_t _current;

public:

  CachedNMTInformation() : _ranges(nullptr), _mem_tags(nullptr),
                           _count(0), _capacity(0), _current(0) {}

  ~CachedNMTInformation();

  // Calls func on all intersections between the cached NMT regions and from/to.
  template <typename F>
  void visit_intersections(const void* from, const void* to, F func) const {
    // We optimize for sequential lookups. Since this class is used when a list
    // of OS mappings is scanned (VirtualQuery, /proc/pid/maps), and these lists
    // are usually sorted in order of addresses, ascending.
    if (_count == 0) {
      return;
    }
    assert(_current <= _count, "Should be impossible for _current to be out of range");

    // If this VMA starts before the end of the last NMT region completely visited, it arrived out of order.
    // Reset the search.
    if (_current > 0 && from < _ranges[_current - 1].to) {
      _current = 0;
    }

    for (uintx i = _current; i < _count; i++) {
      // If this VMA is entirely beyond this NMT region, do next NMT region.
      if (_ranges[i].to <= from) {
        _current = i + 1;
        continue;
      }
      // If this NMT region is entirely beyond this VMA, do next VMA.
      if (to <= _ranges[i].from) {
        break;
      }
      // There's intersection
      func(MAX2(from, _ranges[i].from), MIN2(to, _ranges[i].to), _mem_tags[i]);
      if (_ranges[i].to <= to) {
        // The NMT region ends within this VMA. No later VMA can intersect it.
        // Otherwise, it extends beyond this VMA (ie. thread stack split with guard page).
        _current = i + 1;
      }
    }
  }

  bool add(const void* from, const void* to, MemTag mem_tag);

  // Given a vma [from, to), find all regions that intersect with this vma and
  // fill out their collective flags into bm.
  void lookup(const void* from, const void* to, ResourceBitMap& bm) const;

  bool do_allocation_site(const VirtualMemoryRegion* rgn) override;

  // Iterate all NMT virtual memory regions and fill this cache.
  bool fill_from_nmt();
};

#endif // SHARE_NMT_NMTVMACACHE_HPP

