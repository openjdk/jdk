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
 * @test id=zmm
 * @bug 8400461
 * @summary C2 fill intrinsic on AVX-512 must not corrupt memory when the
 *          destination is not element-aligned (64-byte vector path).
 * @requires vm.compiler2.enabled & os.simpleArch == "x64"
 * @library /test/hotspot/jtreg
 * @run junit/othervm -XX:+UnlockDiagnosticVMOptions -XX:UseAVX=3 -XX:CopyAVX3Threshold=0
 *                    ${test.main.class}
 */

/*
 * @test id=ymm
 * @bug 8400461
 * @summary C2 fill intrinsic on AVX-512 must not corrupt memory when the
 *          destination is not element-aligned (32-byte vector path).
 * @requires vm.compiler2.enabled & os.simpleArch == "x64"
 * @library /test/hotspot/jtreg
 * @run junit/othervm -XX:+UnlockDiagnosticVMOptions -XX:UseAVX=3 -XX:CopyAVX3Threshold=4096
 *                    ${test.main.class}
 */

import compiler.lib.verify.Verify;
import org.junit.jupiter.api.Test;

import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.util.Arrays;

final class TestUnalignedFill {

    static final ValueLayout.OfInt INT = ValueLayout.JAVA_INT_UNALIGNED;
    static final ValueLayout.OfShort SHORT = ValueLayout.JAVA_SHORT_UNALIGNED;

    static final int[] IA = new int[300];
    static final short[] SA = new short[600];
    static final MemorySegment IS = MemorySegment.ofArray(IA);
    static final MemorySegment SS = MemorySegment.ofArray(SA);

    static void fillInt(int v) {
        for (int i = 0; i < 256; i++) {
            IS.set(INT, 3L + 4L * i, v);
        }
    }

    static void fillShort(short v) {
        for (int i = 0; i < 256; i++) {
            SS.set(SHORT, 1L + 2L * i, v);
        }
    }

    // Stores into a byte[] are mismatched accesses, which C2 does not
    // intrinsify, so the same stores there give the expected bytes.
    @Test
    void testIntFill() {
        int v = 0x11223344;
        byte[] expected = new byte[IA.length * 4];
        Arrays.fill(expected, (byte) 0x22);
        MemorySegment e = MemorySegment.ofArray(expected);
        for (int i = 0; i < 256; i++) {
            e.set(INT, 3L + 4L * i, v);
        }
        for (int i = 0; i < 20_000; i++) {
            Arrays.fill(IA, 0x22222222);
            fillInt(v);
            Verify.checkEQ(expected, IS.toArray(ValueLayout.JAVA_BYTE));
        }
    }

    @Test
    void testShortFill() {
        short v = (short) 0x5566;
        byte[] expected = new byte[SA.length * 2];
        Arrays.fill(expected, (byte) 0x22);
        MemorySegment e = MemorySegment.ofArray(expected);
        for (int i = 0; i < 256; i++) {
            e.set(SHORT, 1L + 2L * i, v);
        }
        for (int i = 0; i < 20_000; i++) {
            Arrays.fill(SA, (short) 0x2222);
            fillShort(v);
            Verify.checkEQ(expected, SS.toArray(ValueLayout.JAVA_BYTE));
        }
    }
}
