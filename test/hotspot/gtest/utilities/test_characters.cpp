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
#include "unittest.hpp"
#include "utilities/characters.hpp"
#include "utilities/permitForbiddenFunctions.hpp"

#include <stdio.h>

// Bytes of 0x80 and above are negative as char or signed char.  Characters
// must give what the C library gives for the same byte as unsigned char,
// and must not pass the negative value on.
TEST(Characters, bytes) {
#define CHECK_CLASSIFY(name)                                                    \
  {                                                                             \
    bool expected = permit_forbidden_function::name(static_cast<int>(u)) != 0;  \
    EXPECT_EQ(Characters::name(static_cast<char>(u)), expected)                 \
      << #name "((char)" << b << ")";                                           \
    EXPECT_EQ(Characters::name(static_cast<signed char>(u)), expected)          \
      << #name "((signed char)" << b << ")";                                    \
    EXPECT_EQ(Characters::name(u), expected)                                    \
      << #name "((unsigned char)" << b << ")";                                  \
    EXPECT_EQ(Characters::name(b), expected)                                    \
      << #name "((int)" << b << ")";                                            \
    EXPECT_EQ(Characters::name(static_cast<jchar>(b)), expected)                \
      << #name "((jchar)" << b << ")";                                          \
  }
#define CHECK_CONVERT(name)                                                     \
  {                                                                             \
    int expected = permit_forbidden_function::name(static_cast<int>(u));        \
    EXPECT_EQ(Characters::name(static_cast<char>(u)), expected) << b;           \
    EXPECT_EQ(Characters::name(static_cast<signed char>(u)), expected) << b;    \
    EXPECT_EQ(Characters::name(u), expected) << b;                              \
    EXPECT_EQ(Characters::name(b), expected) << b;                              \
  }
  for (int b = 0; b <= 0xff; b++) {
    unsigned char u = static_cast<unsigned char>(b);
    CHECK_CLASSIFY(isalnum)
    CHECK_CLASSIFY(isalpha)
    CHECK_CLASSIFY(isblank)
    CHECK_CLASSIFY(iscntrl)
    CHECK_CLASSIFY(isdigit)
    CHECK_CLASSIFY(isgraph)
    CHECK_CLASSIFY(islower)
    CHECK_CLASSIFY(isprint)
    CHECK_CLASSIFY(ispunct)
    CHECK_CLASSIFY(isspace)
    CHECK_CLASSIFY(isupper)
    CHECK_CLASSIFY(isxdigit)
    CHECK_CONVERT(tolower)
    CHECK_CONVERT(toupper)
    bool ascii = b <= 0x7f;
    EXPECT_EQ(Characters::is_ascii(static_cast<char>(u)), ascii) << b;
    EXPECT_EQ(Characters::is_ascii(static_cast<signed char>(u)), ascii) << b;
    EXPECT_EQ(Characters::is_ascii(u), ascii) << b;
    EXPECT_EQ(Characters::is_ascii(b), ascii) << b;
  }
#undef CHECK_CLASSIFY
#undef CHECK_CONVERT
}

// An int outside the range of unsigned char, EOF included, is no character.
TEST(Characters, out_of_range) {
  const int values[] = { EOF, -128, -1000, 0x100, 0x141, 0x4e00, 0xffff };
  for (int c : values) {
    EXPECT_FALSE(Characters::isalnum(c)) << c;
    EXPECT_FALSE(Characters::isprint(c)) << c;
    EXPECT_FALSE(Characters::isspace(c)) << c;
    EXPECT_FALSE(Characters::is_ascii(c)) << c;
    EXPECT_EQ(Characters::tolower(c), c) << c;
    EXPECT_EQ(Characters::toupper(c), c) << c;
  }
}

// A jchar above 0xff is no byte either, even where its low byte is a letter.
TEST(Characters, wide_jchar) {
  const jchar values[] = { 0x100, 0x141, 0x3042, 0x4e00, 0xff21, 0xffff };
  for (jchar c : values) {
    EXPECT_FALSE(Characters::isalnum(c)) << c;
    EXPECT_FALSE(Characters::isprint(c)) << c;
    EXPECT_FALSE(Characters::isspace(c)) << c;
  }
}
