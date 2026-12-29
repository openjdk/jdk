/*
 * Copyright (c) 2017, 2026, Oracle and/or its affiliates. All rights reserved.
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

#ifndef SHARE_GC_Z_ZLARGEPAGES_INLINE_HPP
#define SHARE_GC_Z_ZLARGEPAGES_INLINE_HPP

#include "gc/z/zLargePages.hpp"

inline bool ZLargePages::is_enabled() {
  return _state != Disabled;
}

inline bool ZLargePages::is_explicit() {
  return _state == Explicit;
}

inline bool ZLargePages::is_transparent() {
  return _state == Transparent;
}

inline bool ZLargePages::is_collapse() {
  return _state == Collapse;
}

inline bool ZLargePages::should_try_fallocate() {
  // To use madvise(MADV_HUGEPAGE) we cannot use fallocate as the pages are created before we have
  // a memory range. When using explict large pages other allocation modes are more efficient.
  return LINUX_ONLY(!is_transparent() && !is_explicit()) NOT_LINUX(false);
}

#endif // SHARE_GC_Z_ZLARGEPAGES_INLINE_HPP
