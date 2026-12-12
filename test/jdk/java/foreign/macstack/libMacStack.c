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
 */

#include "export.h"

struct S1 {
    int x;
};

// Struct passed field-wise on the stack
struct S2 {
    float x;
};

// a8 and a10 are packed on the stack, a9 is passed in registers,
// make sure it doesn't affect stack position of a10.
EXPORT float stack_struct1(
    void(*cb)(double, double, double, double,
              double, double, double, double,
              float, struct S1, float),
    double a0, double a1, double a2, double a3,
    double a4, double a5, double a6, double a7,
    float a8, struct S1 a9, float a10) {
    cb(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10);
    return a10;
}

// stack padding before struct affects a9
EXPORT struct S1 stack_struct2(
    void(*cb)(long long, long long, long long, long long,
              long long, long long, long long, long long,
              int, struct S1),
    long long a0, long long a1, long long a2, long long a3,
    long long a4, long long a5, long long a6, long long a7,
    int a8, struct S1 a9) {
    cb(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9);
    return a9;
}

// stack padding after struct affects a10
EXPORT long long stack_struct3(
    void(*cb)(long long, long long, long long, long long,
              long long, long long, long long, long long,
              int, struct S1, long long),
    long long a0, long long a1, long long a2, long long a3,
    long long a4, long long a5, long long a6, long long a7,
    int a8, struct S1 a9, long long a10) {
    cb(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10);
    return a10;
}

// no prefix stack padding for field-wise structs
EXPORT struct S2 stack_struct4(
    void(*cb)(double, double, double, double,
              double, double, double, double,
              float, struct S2),
    double a0, double a1, double a2, double a3,
    double a4, double a5, double a6, double a7,
    float a8, struct S2 a9) {
    cb(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9);
    return a9;
}

// no suffix stack padding for field-wise structs
EXPORT float stack_struct5(
    void(*cb)(double, double, double, double,
              double, double, double, double,
              float, struct S2, float),
    double a0, double a1, double a2, double a3,
    double a4, double a5, double a6, double a7,
    float a8, struct S2 a9, float a10) {
    cb(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10);
    return a10;
}
