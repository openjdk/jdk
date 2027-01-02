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
// <cmath> provides what <math.h> provides, plus additional overloads for the
// arithmetic types (C++17 29.9.1), the std::abs overloads (29.9.2), the
// three-argument hypot (29.9.3), the classification and comparison functions
// that C provides as macros (29.9.4), and the mathematical special functions
// (29.9.5).
//
// The functions inherited from the C library do not throw exceptions
// (C++17 20.5.5.12/2). None of them are already forbidden for HotSpot.
//
// <math.h> is included as well, so that the global namespace has the same
// declarations it had when HotSpot included <math.h> directly. With libstdc++
// on glibc, <cmath> alone leaves only the C functions there, without the
// overloads for float and long double: fma on floats would then compute in
// double, and isnan and isfinite would not be declared at all. We prefer to
// use the names in the global namespace.
//
// forbidden:
// * The mathematical special functions (std::assoc_laguerre through
//   std::sph_neumann, 29.9.5). They are not C functions, so the guarantee
//   above does not apply to them. libstdc++ throws std::domain_error for
//   some invalid arguments, and libc++ provides few of them.
// * The three-argument std::hypot. It is not a C function either, and is not
//   specified as noexcept.

// Windows only defines M_PI and friends if this is set before the first
// include of <math.h>.
#ifdef _WINDOWS
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#endif

BEGIN_ALLOW_FORBIDDEN_FUNCTIONS
#include "utilities/vmassert_uninstall.hpp"

#include <cmath>
#include <math.h>

#include "utilities/vmassert_reinstall.hpp" // don't reorder
END_ALLOW_FORBIDDEN_FUNCTIONS

#endif // SHARE_CPPSTDLIB_CMATH_HPP
