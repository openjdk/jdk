#!/bin/bash

#
# Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
# DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
#
# This code is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License version 2 only, as
# published by the Free Software Foundation.
#
# This code is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
# version 2 for more details (a copy is included in the LICENSE file that
# accompanied this code).
#
# You should have received a copy of the GNU General Public License version
# 2 along with this work; if not, write to the Free Software Foundation,
# Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
#
# Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
# or visit www.oracle.com if you need additional information or have any
# questions.
#

# For manual invocation

# WithRadixSort | NoRadixSort
USE_RADIX_SORT=NoRadixSort

SPP=../../../../../../make/jdk/src/classes/build/tools/spp/Spp.java
IN=DualPivotQuicksort.java.template
OUT=DualPivotQuicksort.java

OPTS="$SPP -nel -K$USE_RADIX_SORT -i$IN -o$OUT"

rm -rf $OUT

java $OPTS -DType=""     -Dtype=""     -DTYPE=""     -KBegin    -K""                 -K""          -K""         -K""
java $OPTS -DType=Int    -Dtype=int    -DTYPE=INT    -KAllTypes -KIntLongFloatDouble -KIntLong     -KIntFloat   -KInt
java $OPTS -DType=Long   -Dtype=long   -DTYPE=LONG   -KAllTypes -KIntLongFloatDouble -KIntLong     -KLongDouble -KLong
java $OPTS -DType=""     -Dtype=byte   -DTYPE=""     -KAllTypes -KByteCharShort      -K""          -K""         -KByte
java $OPTS -DType=""     -Dtype=char   -DTYPE=""     -KAllTypes -KByteCharShort      -KCharShort   -K""         -KChar
java $OPTS -DType=""     -Dtype=short  -DTYPE=""     -KAllTypes -KByteCharShort      -KCharShort   -K""         -KShort
java $OPTS -DType=Float  -Dtype=float  -DTYPE=FLOAT  -KAllTypes -KIntLongFloatDouble -KFloatDouble -KIntFloat   -KFloat
java $OPTS -DType=Double -Dtype=double -DTYPE=DOUBLE -KAllTypes -KIntLongFloatDouble -KFloatDouble -KLongDouble -KDouble
java $OPTS -DType=""     -Dtype=""     -DTYPE=""     -KEnd      -K""                 -K""          -K""         -K""
