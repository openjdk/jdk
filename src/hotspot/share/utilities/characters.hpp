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

#ifndef SHARE_UTILITIES_CHARACTERS_HPP
#define SHARE_UTILITIES_CHARACTERS_HPP

#include "cppstdlib/limits.hpp"
#include "jni.h"
#include "utilities/permitForbiddenFunctions.hpp"

// This class provides wrappers for various (byte oriented) character processing
// functions in the C library. Only characters that can fit in a byte are handled.
// All other values (notably, jchar values higher than 0xff) are treated as invalid
// or non-printable, even though they might be printable characters when using
// proper wide-character APIs.
//
// Do not use this class if you need to correctly handle wide characters. This
// class is typically used by HotSpot logging code that doesn't care about wide
// characters.
//
// The wrappers make sure that invalid values are not passed to the C library, as
// some strict implementations (e.g., NetBSD) may abort on such values.
class Characters {
  static constexpr auto max_byte = std::numeric_limits<unsigned char>::max();

public:
#define CLASSIFY(name)                                                \
  static bool name(int c) {                                           \
    return c >= 0 && c <= max_byte && permit_forbidden_function::name(c) != 0; \
  }                                                                   \
  static bool name(unsigned char c) {                                 \
    return name(static_cast<int>(c));                                 \
  }                                                                   \
  static bool name(char c) {                                          \
    return name(static_cast<int>(static_cast<unsigned char>(c)));     \
  }                                                                   \
  static bool name(signed char c) {                                   \
    return name(static_cast<int>(static_cast<unsigned char>(c)));     \
  }                                                                   \
  static bool name(jchar c) {                                         \
    return name(static_cast<int>(c));                                 \
  }                                                                   \
  template <typename T>                                               \
  static void name(T) = delete;

  CLASSIFY(isalnum)
  CLASSIFY(isalpha)
  CLASSIFY(isblank)
  CLASSIFY(iscntrl)
  CLASSIFY(isdigit)
  CLASSIFY(isgraph)
  CLASSIFY(islower)
  CLASSIFY(isprint)
  CLASSIFY(ispunct)
  CLASSIFY(isspace)
  CLASSIFY(isupper)
  CLASSIFY(isxdigit)
#undef CLASSIFY

#define CONVERT(name)                                                 \
  static int name(int c) {                                            \
    return c >= 0 && c <= max_byte ? permit_forbidden_function::name(c) : c; \
  }                                                                   \
  static int name(char c) {                                           \
    return name(static_cast<int>(static_cast<unsigned char>(c)));     \
  }                                                                   \
  static int name(unsigned char c) {                                  \
    return name(static_cast<int>(c));                                 \
  }                                                                   \
  static int name(signed char c) {                                    \
    return name(static_cast<int>(static_cast<unsigned char>(c)));     \
  }                                                                   \
  template <typename T>                                               \
  static void name(T) = delete;

  CONVERT(tolower)
  CONVERT(toupper)
#undef CONVERT

  // isascii() is not ISO C, has been dropped from POSIX, and is a macro
  // in some C libraries, so it is not forwarded like the others.
  static bool is_ascii(int c) {
    return static_cast<unsigned int>(c) <= 0x7f;
  }
  static bool is_ascii(unsigned char c) {
    return is_ascii(static_cast<int>(c));
  }
  static bool is_ascii(char c) {
    return is_ascii(static_cast<int>(static_cast<unsigned char>(c)));
  }
  static bool is_ascii(signed char c) {
    return is_ascii(static_cast<int>(static_cast<unsigned char>(c)));
  }
  template <typename T>
  static void is_ascii(T) = delete;
};

#endif // SHARE_UTILITIES_CHARACTERS_HPP
