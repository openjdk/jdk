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

/*
 * @test
 * @bug 8399230
 * @summary Test a C2 to C1 calling convention conversion (see JDK-8399230)
 * @library /test/lib /
 * @enablePreview
 * @requires os.simpleArch == "x64" & vm.compiler2.enabled & vm.compiler1.enabled
 * @run main/othervm -XX:CompileCommand=dontinline,${test.main.class}::*
 *                   -XX:CompileCommand=exclude,${test.main.class}::badCall,1000
 *                   -Xbatch ${test.main.class}
 */

package compiler.valhalla.valuetypes;


public class TestC2ToC1CallingConvention {
    static final int ARRAY_SIZE = 100;
    static long[] ARRAY = new long[ARRAY_SIZE];

    static value record Val4Slots(long l0, long l1, long l2, long l3) {}

    // An out of line call to a compiled version of this method passes the last two arguments
    // on the stack
    static long fillStack(long l0, long l1, long l2, long l3, long l4, long l5, long l6, long l7) {
        return l0 + l1 + l2 + l3 + l4 + l5 + l6 + l7;
    }

    // C1 compiled method having to extract an argument from the stack when
    // converting from the C2 to the C1 calling convention.
    // C2 calling convention with Val4Slots scalarized:
    //    oop (val's buffer), val's null marker, and val.l0-l4 go to integer registers
    //    idx goes to the stack
    // If extraction is not performed with the right instruction, some
    // leftover from the fillStack() call can corrupt the value of the argument
    static long badCall(Val4Slots val, int idx) {
        return readArray(idx);
    }

    // C2 compiled method consuming the argument extracted by the C1 method
    // (this is where the crash happened if the argument was corrupted)
    static long readArray(int idx) {
        return ARRAY[idx];
    }

    static void main(String[] args) {
        long res = 0;
        for (int i = 0; i < 200_000; i++) {
            res += fillStack(0, 0, 0, 0, 0, 0, 0xFFFFFFFF00000000L | i, 0xFFFFFFFF00000000L | i);
            res += badCall(new Val4Slots(i, i, i, i), i % ARRAY_SIZE);
        }
        IO.println(res);
    }
}
