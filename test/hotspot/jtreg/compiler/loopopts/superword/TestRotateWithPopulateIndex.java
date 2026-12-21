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
 * @bug 8399358
 * @summary Test auto vectorization of rotations, where rotation count is loop iv.
 * @library /test/lib /
 * @run driver ${test.main.class}
 */

package compiler.loopopts.superword;

import java.util.Arrays;
import java.util.Map;
import java.util.HashMap;

import compiler.lib.ir_framework.*;
import compiler.lib.generators.*;
import static compiler.lib.generators.Generators.G;
import compiler.lib.verify.*;

public class TestRotateWithPopulateIndex {
    private static final RestrictableGenerator<Integer> INT_GEN = Generators.G.ints();
    private static final RestrictableGenerator<Long> LONG_GEN = Generators.G.longs();

    interface TestFunction {
        Object run();
    }


    private static int SIZE = Generators.G.uniformInts(10_000, 12_000).next();

    private static int[] ints = new int[SIZE];
    private static long[] longs = new long[SIZE];
    static {
        Arrays.setAll(ints, i -> INT_GEN.next());
        Arrays.setAll(longs, i -> LONG_GEN.next());
    }

    Map<String, TestFunction> tests = new HashMap<String, TestFunction>();
    Map<String, Object> golds = new HashMap<String, Object>();

    public TestRotateWithPopulateIndex() {
        tests.put("intRotateRightWithPopulateIndex",  TestRotateWithPopulateIndex::intRotateRightWithPopulateIndex);
        tests.put("intRotateLeftWithPopulateIndex",   TestRotateWithPopulateIndex::intRotateLeftWithPopulateIndex);
        tests.put("longRotateRightWithPopulateIndex", TestRotateWithPopulateIndex::longRotateRightWithPopulateIndex);
        tests.put("longRotateLeftWithPopulateIndex",  TestRotateWithPopulateIndex::longRotateLeftWithPopulateIndex);

        // Compute gold value for all test methods before compilation
        for (Map.Entry<String,TestFunction> entry : tests.entrySet()) {
            String name = entry.getKey();
            TestFunction test = entry.getValue();
            Object gold = test.run();
            golds.put(name, gold);
        }
    }

    public static void main(String[] args) {
        TestFramework.run();
    }

    @Run(test = {"intRotateRightWithPopulateIndex",
                 "intRotateLeftWithPopulateIndex",
                 "longRotateRightWithPopulateIndex",
                 "longRotateLeftWithPopulateIndex"})
    public void runTests(RunInfo info) {
        for (Map.Entry<String,TestFunction> entry : tests.entrySet()) {
            String name = entry.getKey();
            TestFunction test = entry.getValue();
            // Recall gold value from before compilation
            Object gold = golds.get(name);
            // Compute new result
            Object result = test.run();
            // Compare gold and new result
            try {
                Verify.checkEQ(gold, result);
            } catch (VerifyException e) {
                throw new RuntimeException("Verify failed for " + name, e);
            }
        }
    }

    @Test
    @IR(applyIfCPUFeatureOr = {"asimd", "true", "avx2", "true"},
        counts = {IRNode.STORE_VECTOR, ">0"})
    @IR(applyIfCPUFeature = {"avx512f", "true"},
        counts = {IRNode.ROTATE_RIGHT_V, ">0"})
    @IR(applyIfCPUFeature = {"asimd", "true"},
        applyIf = {"MaxVectorSize", "<= 16"},
        counts = {IRNode.ROTATE_RIGHT_V, ">0"})
    @IR(applyIfCPUFeatureOr = {"sve", "true", "avx2", "true"},
        counts = {IRNode.POPULATE_INDEX, ">0"})
    public static int[] intRotateRightWithPopulateIndex() {
        int[] out = new int[SIZE];
        for (int i = 0; i < out.length; i++) {
            out[i] = Integer.rotateRight(ints[i], i);
        }
        return out;
    }

    @Test
    @IR(applyIfCPUFeatureOr = {"asimd", "true", "avx2", "true"},
        counts = {IRNode.STORE_VECTOR, ">0"})
    @IR(applyIfCPUFeature = {"avx512f", "true"},
        counts = {IRNode.ROTATE_LEFT_V, ">0"})
    @IR(applyIfCPUFeature = {"asimd", "true"},
        applyIf = {"MaxVectorSize", "<= 16"},
        counts = {IRNode.ROTATE_LEFT_V, ">0"})
    @IR(applyIfCPUFeatureOr = {"sve", "true", "avx2", "true"},
        counts = {IRNode.POPULATE_INDEX, ">0"})
    public static int[] intRotateLeftWithPopulateIndex() {
        int[] out = new int[SIZE];
        for (int i = 0; i < out.length; i++) {
            out[i] = Integer.rotateLeft(ints[i], i);
        }
        return out;
    }

    @Test
    @IR(applyIfCPUFeatureOr = {"asimd", "true", "avx2", "true"},
        counts = {IRNode.STORE_VECTOR, ">0"})
    @IR(applyIfCPUFeature = {"avx512f", "true"},
        counts = {IRNode.ROTATE_RIGHT_V, ">0"})
    @IR(applyIfCPUFeature = {"asimd", "true"},
        applyIf = {"MaxVectorSize", "<= 16"},
        counts = {IRNode.ROTATE_RIGHT_V, ">0"})
    @IR(applyIfCPUFeatureOr = {"sve", "true", "avx2", "true"},
        counts = {IRNode.POPULATE_INDEX, ">0"})
    public static long[] longRotateRightWithPopulateIndex() {
        long[] out = new long[SIZE];
        for (int i = 0; i < out.length; i++) {
            out[i] = Long.rotateRight(longs[i], i);
        }
        return out;
    }

    @Test
    @IR(applyIfCPUFeatureOr = {"asimd", "true", "avx2", "true"},
        counts = {IRNode.STORE_VECTOR, ">0"})
    @IR(applyIfCPUFeature = {"avx512f", "true"},
        counts = {IRNode.ROTATE_LEFT_V, ">0"})
    @IR(applyIfCPUFeature = {"asimd", "true"},
        applyIf = {"MaxVectorSize", "<= 16"},
        counts = {IRNode.ROTATE_LEFT_V, ">0"})
    @IR(applyIfCPUFeatureOr = {"sve", "true", "avx2", "true"},
        counts = {IRNode.POPULATE_INDEX, ">0"})
    public static long[] longRotateLeftWithPopulateIndex() {
        long[] out = new long[SIZE];
        for (int i = 0; i < out.length; i++) {
            out[i] = Long.rotateLeft(longs[i], i);
        }
        return out;
    }
}
