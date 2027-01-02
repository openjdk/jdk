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

#ifndef SHARE_CPPSTDLIB_CMATH_HPP
#define SHARE_CPPSTDLIB_CMATH_HPP

#include "utilities/compilerWarnings.hpp"

// HotSpot usage for <cmath>:
//
// std::abs is permitted, and preferred over an unqualified abs.  The C
// library's abs() is int abs(int); the overloads for other types are C++
// additions, and not every platform's <math.h> or <stdlib.h> declares them
// in the global namespace.  Where it does not, an unqualified abs() of a
// float, double or 64-bit integer silently converts its argument to int.
// std::abs selects the overload by the argument type everywhere.  The
// integer overloads come from <cstdlib>, the floating point ones from here.

BEGIN_ALLOW_FORBIDDEN_FUNCTIONS
#include "utilities/vmassert_uninstall.hpp"

#include <cmath>

#include "utilities/vmassert_reinstall.hpp" // don't reorder
END_ALLOW_FORBIDDEN_FUNCTIONS

#endif // SHARE_CPPSTDLIB_CMATH_HPP
