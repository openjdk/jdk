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

SPP=../../../../../make/jdk/src/classes/build/tools/spp/Spp.java
IN=Sorting.java.template
OUT=Sorting.java

OPTS="$SPP -nel -i$IN -o$OUT"

rm -rf $OUT

java $OPTS -Dtype=""     -DType=""        -KBegin    -K""         -K""                 -K""          -K""
java $OPTS -Dtype=int    -DType=Integer   -KAllTypes -KPrimitives -KIntLongFloatDouble -KIntegerLong -K""
java $OPTS -Dtype=long   -DType=Long      -KAllTypes -KPrimitives -KIntLongFloatDouble -KIntegerLong -K""
java $OPTS -Dtype=byte   -DType=Byte      -KAllTypes -KPrimitives -KByteCharShort      -K""          -K""
java $OPTS -Dtype=char   -DType=Character -KAllTypes -KPrimitives -KByteCharShort      -K""          -K""
java $OPTS -Dtype=short  -DType=Short     -KAllTypes -KPrimitives -KByteCharShort      -K""          -K""
java $OPTS -Dtype=float  -DType=Float     -KAllTypes -KPrimitives -KIntLongFloatDouble -KFloatDouble -KFloat
java $OPTS -Dtype=double -DType=Double    -KAllTypes -KPrimitives -KIntLongFloatDouble -KFloatDouble -KDouble
java $OPTS -Dtype=Point  -DType=Object    -KAllTypes -K""         -K""                 -K""          -KObject
java $OPTS -Dtype=""     -DType=""        -KEnd      -K""         -K""                 -K""          -K""
