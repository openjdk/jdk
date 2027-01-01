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

#include "logging/log.hpp"
#include "nmt/nmtRss.hpp"
#include "nmt/nmtVMACache.hpp"
#include "procMapsParser.hpp"
#include "runtime/os.hpp"
#include "utilities/globalDefinitions.hpp"

void NMTRssSnapshot::collect() {
  CachedNMTInformation nmt_cache;
  if (!nmt_cache.fill_from_nmt()) {
    return;
  }

  constexpr char filename[] = "/proc/self/smaps";
  FILE* f = os::fopen(filename, "r");
  if (f == nullptr) {
    log_warning(nmt)("Failed to open %s for NMT RSS collection.", filename);
    return;
  }

  ProcSmapsInfo info;
  ProcSmapsParser parser(f);
  while (parser.parse_next(info)) {
    if (info.rss == 0) {
      continue;
    }
    // Count RSS for all VMAs not just ones NMT is tracking.
    _total_process_rss += info.rss;

    size_t vma_size = pointer_delta(info.to, info.from, 1);

    // The kernel may have clumped multiple adjacent regions with identical protections together.
    // Distribute RSS proportionally.
    nmt_cache.visit_intersections(info.from, info.to, [&](const void* from, const void* to, MemTag tag){
      size_t nmt_region_size = pointer_delta(to, from, 1);
      // nmt_region_size is already clamped to the VMA size.
      // Avoid overflow
      double contribution_ratio = (double) nmt_region_size / (double)vma_size;
      size_t contribution_amount = (size_t)(info.rss * contribution_ratio);
      _rss_by_tag[NMTUtil::tag_to_index(tag)] += contribution_amount;
      _total_tracked_rss += contribution_amount;
    });
  }
  ::fclose(f);
  _is_valid = true;
}
