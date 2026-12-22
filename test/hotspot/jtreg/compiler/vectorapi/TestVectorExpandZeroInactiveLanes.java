/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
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

package compiler.vectorapi;

import compiler.lib.ir_framework.*;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.VectorMask;
import jdk.test.lib.Asserts;

/**
 * @test
 * @bug 8399618
 * @summary Verify that ByteVector.expand zeros inactive lanes with 2048-bit SVE
 * @library /test/lib /
 * @modules jdk.incubator.vector
 * @run driver ${test.main.class}
 */

public class TestVectorExpandZeroInactiveLanes {
    // Avoid using SPECIES_MAX as 256 lanes byte vector is not supported yet.
    // The issue can also be reproduced with SPECIES_512 because the SVE TBL
    // instruction operates on the entire register. On 2048-bit SVE machines,
    // 0xff is a valid index, so inactive lanes will not be zeroed out by the
    // out-of-range behavior of TBL. If the Expand implementation does not
    // explicitly zero out these lanes, the result will be incorrect.
    private static final byte[] result = new byte[ByteVector.SPECIES_512.length()];

    @Test
    @IR(counts = { IRNode.EXPAND_VB, IRNode.VECTOR_SIZE_64, "= 1" },
        applyIfCPUFeature = { "sve", "true" },
        applyIf = { "MaxVectorSize", "= 256" })
    public static void testExpand(VectorMask<Byte> mask) {
        // This will broadcast the entire SVE register with the value 42.
        ByteVector vector = ByteVector.broadcast(ByteVector.SPECIES_512, (byte) 42);
        vector.expand(mask).intoArray(result, 0);
    }

    @Run(test = "testExpand")
    @Warmup(10000)
    public static void runTest() {
        VectorMask<Byte> mask = ByteVector.SPECIES_512.maskAll(false);
        testExpand(mask);
        for (byte lane : result) {
            Asserts.assertEquals(lane, (byte) 0);
        }
    }

    public static void main(String[] args) {
        TestFramework.runWithFlags("--add-modules=jdk.incubator.vector");
    }
}
