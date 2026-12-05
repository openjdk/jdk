/*
 * Copyright (c) 2026, IBM and/or its affiliates. All rights reserved.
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
package compiler.c2.irTests;

import compiler.lib.ir_framework.*;
import compiler.lib.generators.Generator;

import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.net.MalformedURLException;
import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Paths;
import java.util.Arrays;

import jdk.internal.util.Preconditions;

import compiler.whitebox.CompilerWhiteBoxTest;
import jdk.test.whitebox.WhiteBox;

import static compiler.lib.generators.Generators.*;

/*
 * @test
 * @bug 8361837
 * @summary C2: investigate intrinsification of Preconditions.checkFromToIndex() and Preconditions.checkFromIndexSize()
 * @requires vm.compiler2.enabled
 * @modules java.base/jdk.internal.util
 * @library /test/lib /
 * @build jdk.test.whitebox.WhiteBox
 *
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm -ea -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI -XX:-BackgroundCompilation ${test.main.class}
 */
public class TestCheckIndexIntrinsics {
    // private static final Random RNG = Utils.getRandomInstance();

    private static final Generator<Integer> INT_RNG = G.ints();
    private static final Generator<Long> LONG_RNG = G.longs();
    private static final WhiteBox WHITE_BOX = WhiteBox.getWhiteBox();

    public static void main(String[] args) throws Exception {
        TestFramework.runWithFlags("-XX:LoopMaxUnroll=0",
                "--add-modules", "java.base",
                "--add-exports", "java.base/jdk.internal.util=ALL-UNNAMED");
        testCorrectness();
    }

    // Calling intrinsified Preconditions directly.
    public static int checkIndex(int index, int length) {
        return Preconditions.checkIndex(index, length, null);
    }

    public static int checkFromToIndex(int fromIndex, int toIndex, int length) {
        return Preconditions.checkFromToIndex(fromIndex, toIndex, length, null);
    }

    public static int checkFromIndexSize(int fromIndex, int size, int length) {
        return Preconditions.checkFromIndexSize(fromIndex, size, length, null);
    }

    public static long checkIndexL(long index, long length) {
        return Preconditions.checkIndex(index, length, null);
    }

    public static long checkFromToIndexL(long fromIndex, long toIndex, long length) {
        return Preconditions.checkFromToIndex(fromIndex, toIndex, length, null);
    }

    public static long checkFromIndexSizeL(long fromIndex, long size, long length) {
        return Preconditions.checkFromIndexSize(fromIndex, size, length, null);
    }

    // Alternative unintrinsified bytecode functions, as in
    // jdk.internal.util.Preconditions. Used as ground truth.
    public static int unintrinsifiedCheckIndex(int index, int length) {
        if (index < 0 || index >= length)
            throw new IndexOutOfBoundsException("oob");
        return index;
    }

    public static int unintrinsifiedCheckFromToIndex(int fromIndex, int toIndex, int length) {
        if (fromIndex < 0 || fromIndex > toIndex || toIndex > length)
            throw new IndexOutOfBoundsException("oob");
        return fromIndex;
    }

    public static int unintrinsifiedCheckFromIndexSize(int fromIndex, int size, int length) {
        if ((length | fromIndex | size) < 0 || size > length - fromIndex)
            throw new IndexOutOfBoundsException("oob");
        return fromIndex;
    }

    // Corresponding long versions
    public static long unintrinsifiedCheckIndexL(long index, long length) {
        if (index < 0 || index >= length)
            throw new IndexOutOfBoundsException("oob");
        return index;
    }

    public static long unintrinsifiedCheckFromToIndexL(long fromIndex, long toIndex, long length) {
        if (fromIndex < 0 || fromIndex > toIndex || toIndex > length)
            throw new IndexOutOfBoundsException("oob");
        return fromIndex;
    }

    public static long unintrinsifiedCheckFromIndexSizeL(long fromIndex, long size, long length) {
        if ((length | fromIndex | size) < 0 || size > length - fromIndex)
            throw new IndexOutOfBoundsException("oob");
        return fromIndex;
    }

    // Controlled test without intrinsics, should not have range checks (and traps)
    // to begin with.
    @Test
    @IR(counts = { IRNode.COUNTED_LOOP, ">= 1" })
    @IR(failOn = { IRNode.RANGE_CHECK_TRAP })
    public static void testUnintrinsifiedCheckIndex(int start, int stop, int length, int offset) {
        final int scale = 2;
        final int stride = 1;

        for (int i = start; i < stop; i += stride) {
            unintrinsifiedCheckIndex(scale * i + offset, length);
        }
    }

    // Same but for longs
    @Test
    @IR(counts = { IRNode.COUNTED_LOOP, ">= 1" })
    @IR(failOn = { IRNode.RANGE_CHECK_TRAP })
    public static void testUnintrinsifiedCheckIndexL(long start, long stop, long length, long offset) {
        final long scale = 2;
        final long stride = 1;

        for (long i = start; i < stop; i += stride) {
            unintrinsifiedCheckIndexL(scale * i + offset, length);
        }
    }

    // Test range check (and trap) successfully eliminated
    @Test
    @IR(failOn = { IRNode.COUNTED_LOOP })
    @IR(counts = { IRNode.RANGE_CHECK_TRAP, "1" }, phase = CompilePhase.AFTER_PARSING)
    @IR(failOn = { IRNode.RANGE_CHECK_TRAP }) // phase = CompilePhase.BEFORE_MATCHING
    public static void testCheckIndex(int start, int stop, int length, int offset) {
        final int scale = 2;
        final int stride = 1;

        for (int i = start; i < stop; i += stride) {
            checkIndex(scale * i + offset, length);
        }
    }

    // Same but for longs
    @Test
    @IR(failOn = { IRNode.COUNTED_LOOP })
    @IR(counts = { IRNode.RANGE_CHECK_TRAP, "1" }, phase = CompilePhase.AFTER_PARSING)
    @IR(failOn = { IRNode.RANGE_CHECK_TRAP }) // phase = CompilePhase.BEFORE_MATCHING
    public static void testCheckIndexL(long start, long stop, long length, long offset) {
        final long scale = 2;
        final long stride = 1;

        for (long i = start; i < stop; i += stride) {
            checkIndexL(scale * i + offset, length);
        }
    }

    @Run(test = {
            "testUnintrinsifiedCheckIndex",
            "testUnintrinsifiedCheckIndexL",
            "testCheckIndex",
            "testCheckIndexL"
    })
    private void testCheckIndex_runner() {
        testUnintrinsifiedCheckIndex(0, 100, 200, 0);
        testUnintrinsifiedCheckIndexL(0, 100, 200, 0);
        testCheckIndex(0, 100, 200, 0);
        testCheckIndexL(0, 100, 200, 0);
    }

    @Test
    @IR(counts = { IRNode.COUNTED_LOOP, "3" }) // pre/main/post loops
    @IR(failOn = { IRNode.RANGE_CHECK_TRAP })
    public static void testUnintrinsifiedCheckFromToIndex(int start, int stop, int length, int offset, int size) {
        final int scale = 2;
        final int stride = 1;

        for (int i = start; i < stop; i += stride) {
            int from = scale * i + offset;
            int to = from + size;

            unintrinsifiedCheckFromToIndex(from, to, length);
        }
    }

    @Test
    @IR(counts = { IRNode.COUNTED_LOOP, "1" }) // inner counted loop of the strip mined
    @IR(failOn = { IRNode.RANGE_CHECK_TRAP })
    public static void testUnintrinsifiedCheckFromToIndexL(long start, long stop, long length, long offset, long size) {
        final long scale = 2;
        final long stride = 1;

        for (long i = start; i < stop; i += stride) {
            long from = scale * i + offset;
            long to = from + size;

            unintrinsifiedCheckFromToIndexL(from, to, length);
        }
    }

    @Test
    @IR(counts = { IRNode.RANGE_CHECK_TRAP, "3" }, phase = CompilePhase.AFTER_PARSING)
    @IR(failOn = { IRNode.COUNTED_LOOP, IRNode.LOOP, IRNode.RANGE_CHECK_TRAP })
    public static void testCheckFromToIndex(int start, int stop, int length, int offset, int size) {
        final int scale = 2;
        final int stride = 1;

        for (int i = start; i < stop; i += stride) {
            int from = scale * i + offset;
            int to = from + size;

            checkFromToIndex(from, to, length);
        }
    }

    @Test
    @IR(counts = { IRNode.RANGE_CHECK_TRAP, "3" }, phase = CompilePhase.AFTER_PARSING)
    @IR(failOn = { IRNode.COUNTED_LOOP, IRNode.LOOP, IRNode.RANGE_CHECK_TRAP })
    public static void testCheckFromToIndexL(long start, long stop, long length, long offset, long size) {
        final long scale = 2;
        final long stride = 1;

        for (long i = start; i < stop; i += stride) {
            long from = scale * i + offset;
            long to = from + size;

            checkFromToIndexL(from, to, length);
        }
    }

    @Run(test = {
            "testUnintrinsifiedCheckFromToIndex",
            "testUnintrinsifiedCheckFromToIndexL",
            "testCheckFromToIndex",
            "testCheckFromToIndexL"
    })
    private void testCheckFromToIndex_runner() {
        testUnintrinsifiedCheckFromToIndex(0, 100, 210, 0, 10);
        testUnintrinsifiedCheckFromToIndexL(0, 100, 210, 0, 10);
        testCheckFromToIndex(0, 100, 210, 0, 10);
        testCheckFromToIndexL(0, 100, 210, 0, 10);
    }

    @Test
    @IR(counts = { IRNode.COUNTED_LOOP, "3" }) // pre/main/post loops
    @IR(failOn = { IRNode.RANGE_CHECK_TRAP })
    public static void testUnintrinsifiedFromIndexSize(int start, int stop, int length, int offset, int size) {
        final int scale = 2;
        final int stride = 1;

        for (int i = start; i < stop; i += stride) {
            int from = scale * i + offset;

            unintrinsifiedCheckFromIndexSize(from, size, length);
        }
    }

    @Test
    @IR(counts = { IRNode.COUNTED_LOOP, "1" })
    @IR(failOn = { IRNode.RANGE_CHECK_TRAP })
    public static void testUnintrinsifiedFromIndexSizeL(long start, long stop, long length, long offset, long size) {
        final long scale = 2;
        final long stride = 1;

        for (long i = start; i < stop; i += stride) {
            long from = scale * i + offset;

            unintrinsifiedCheckFromIndexSizeL(from, size, length);
        }
    }

    @Test
    @IR(counts = { IRNode.RANGE_CHECK_TRAP, "3" }, phase = CompilePhase.AFTER_PARSING)
    @IR(failOn = { IRNode.COUNTED_LOOP, IRNode.LOOP, IRNode.RANGE_CHECK_TRAP })
    public static void testCheckFromIndexSize(int start, int stop, int length, int offset, int size) {
        final int scale = 2;
        final int stride = 1;

        for (int i = start; i < stop; i += stride) {
            int from = scale * i + offset;

            checkFromIndexSize(from, size, length);
        }
    }

    @Test
    @IR(counts = { IRNode.RANGE_CHECK_TRAP, "3" }, phase = CompilePhase.AFTER_PARSING)
    @IR(failOn = { IRNode.COUNTED_LOOP, IRNode.LOOP, IRNode.RANGE_CHECK_TRAP })
    public static void testCheckFromIndexSizeL(long start, long stop, long length, long offset, long size) {
        final long scale = 2;
        final long stride = 1;

        for (long i = start; i < stop; i += stride) {
            long from = scale * i + offset;

            checkFromIndexSizeL(from, size, length);
        }
    }

    @Run(test = {
            "testUnintrinsifiedFromIndexSize",
            "testUnintrinsifiedFromIndexSizeL",
            "testCheckFromIndexSize",
            "testCheckFromIndexSizeL"
    })
    private void testCheckFromIndexSize_runner() {
        testUnintrinsifiedFromIndexSize(0, 100, 210, 0, 10);
        testUnintrinsifiedFromIndexSizeL(0, 100, 210, 0, 10);
        testCheckFromIndexSize(0, 100, 210, 0, 10);
        testCheckFromIndexSizeL(0, 100, 210, 0, 10);
    }

    private static void assertIsCompiled(Method m) {
        if (!WHITE_BOX.isMethodCompiled(m)
                || WHITE_BOX.getMethodCompilationLevel(m) != CompilerWhiteBoxTest.COMP_LEVEL_FULL_OPTIMIZATION) {
            throw new AssertionError("should still be compiled");
        }
    }

    private static void assertIsNotCompiled(Method m) {
        if (WHITE_BOX.isMethodCompiled(m)
                && WHITE_BOX.getMethodCompilationLevel(m) == CompilerWhiteBoxTest.COMP_LEVEL_FULL_OPTIMIZATION) {
            throw new AssertionError("should have been deoptimized: " + m);
        }
    }

    private static void compile(Method m) {
        WHITE_BOX.enqueueMethodForCompilation(m, CompilerWhiteBoxTest.COMP_LEVEL_FULL_OPTIMIZATION);
        assertIsCompiled(m);
    }

    // Reason_intrinsic for the non-negative and limit guards, Reason_range_check for the unsigned
    // range checks. Out-of-bounds traps use Action_none and the limit guard (length == MAX_VALUE)
    // uses Action_make_not_entrant.
    private static int getPreconditionsTrapCount() {
        return WHITE_BOX.getDeoptCount("intrinsic", "none")
                + WHITE_BOX.getDeoptCount("range_check", "none")
                + WHITE_BOX.getDeoptCount("intrinsic", "make_not_entrant");
    }

    public static ClassLoader newClassLoader() {
        try {
            return new URLClassLoader(new URL[] {
                    Paths.get(System.getProperty("test.classes", ".")).toUri().toURL(),
            }, null);
        } catch (MalformedURLException e) {
            throw new RuntimeException("Unexpected URL conversion failure", e);
        }
    }

    private static Method loadAndCompileCopyOfMethod(Method method) throws Exception {
        Class<?> clazz = newClassLoader().loadClass(TestCheckIndexIntrinsics.class.getName());
        String name = method.getName();
        Class<?> type = method.getReturnType();

        Method m = method.getParameterCount() == 2
                ? clazz.getDeclaredMethod(name, type, type)
                : clazz.getDeclaredMethod(name, type, type, type);
        Object[] compileArgs = method.getParameterCount() == 2
                ? (type == long.class ? new Object[] { 1L, 2L } : new Object[] { 1, 2 })
                : (type == long.class ? new Object[] { 1L, 2L, 3L } : new Object[] { 1, 2, 3 });

        assertIsNotCompiled(m);

        // Invoke once with "good" args (no deopt) to make sure classes are fully loaded and linked
        m.invoke(null, compileArgs);
        compile(m);

        return m;
    }

    private static void testShouldTrapAndThrow(Method method, Object[] args) throws Exception {
        Method m = loadAndCompileCopyOfMethod(method);

        int trapsBefore = getPreconditionsTrapCount();
        try {
            m.invoke(null, args);
            throw new AssertionError(String.format("%s(%s): should have thrown", method, Arrays.toString(args)));
        } catch (InvocationTargetException e) {
            if (!(e.getCause() instanceof IndexOutOfBoundsException)) {
                throw new AssertionError("unexpected exception", e);
            }
        }
        assertIsCompiled(m);
        if (getPreconditionsTrapCount() - trapsBefore != 1) {
            throw new AssertionError(String.format("%s(%s): expected exactly one uncommon trap",
                    method, Arrays.toString(args)));
        }

        // A repeated invocation still enter the intrinsic code, traps again, but should not
        // deoptimize the method.
        trapsBefore = getPreconditionsTrapCount();
        try {
            m.invoke(null, args);
            throw new AssertionError(String.format("%s(%s): should have thrown", method, Arrays.toString(args)));
        } catch (InvocationTargetException e) {
            if (!(e.getCause() instanceof IndexOutOfBoundsException)) {
                throw new AssertionError("unexpected exception", e);
            }

            assertIsCompiled(m); // no de-opt of the compiled code
            if (getPreconditionsTrapCount() - trapsBefore != 1) {
                throw new AssertionError(String.format("%s(%s): expected the repeated invocation to trap again",
                        method, Arrays.toString(args)));
            }
        }
    }

    private static void assertEqual(Method groundTruth, Method intrinsified, Object[] args)
            throws Exception {
        try {
            boolean oob = false;
            Object expected = null;
            try {
                expected = groundTruth.invoke(null, args);
            } catch (InvocationTargetException e) {
                if (!(e.getCause() instanceof IndexOutOfBoundsException)) {
                    throw new AssertionError("unexpected exception", e);
                }

                oob = true;
            }

            // The checkFromToIndex / checkFromIndexSize intrinsics guard the limit of their closed
            // range checks with `length < MAX_VALUE` (range check elimination requires a
            // non-negative limit). `length == MAX_VALUE` is valid input on which they deopt once
            // and give up the intrinsic at that call site.
            Class<?> lengthType = intrinsified.getParameterTypes()[args.length - 1];
            long lengthArg = ((Number) args[args.length - 1]).longValue();
            if (intrinsified.getName().startsWith("checkFrom")
                    && lengthArg == (lengthType == long.class ? Long.MAX_VALUE : Integer.MAX_VALUE)) {
                testShouldDeoptOnMaxLimit(intrinsified, args, expected, oob);
                return;
            }

            // if out-of-bounds, make sure the intrinsic traps and throws
            if (oob) {
                testShouldTrapAndThrow(intrinsified, args);
                return;
            }

            // load a new copy with clean method states
            intrinsified = loadAndCompileCopyOfMethod(intrinsified);

            int trapsBefore = getPreconditionsTrapCount();
            Object observed = intrinsified.invoke(null, args);
            // The checks are exact: every valid input, including the empty-range
            // edge cases (from == to, size == 0), passes in compiled code without
            // trapping. The uncommon traps only ever fire for out-of-bounds inputs.
            if (getPreconditionsTrapCount() - trapsBefore != 0) {
                throw new AssertionError(String.format("%s(%s): unexpected trap on valid input",
                        intrinsified.getName(), Arrays.toString(args)));
            }
            assertIsCompiled(intrinsified);

            if (!expected.equals(observed)) {
                throw new AssertionError(String.format("expected %s, got %s", expected, observed));
            }
        } catch (AssertionError e) {
            throw new AssertionError(String.format("%s(%s)", intrinsified.getName(), Arrays.toString(args)), e);
        }
    }

    // On `length == MAX_VALUE` the limit guard (length < MAX_VALUE) deopts the method once with
    // (Action_make_not_entrant). Execution falls back to interpreter and throws the exception.
    // Subsequent recompilation at the calls site is stopped with too_many_traps.
    private static void testShouldDeoptOnMaxLimit(Method intrinsified, Object[] args, Object expected, boolean oob)
            throws Exception {
        Method m = loadAndCompileCopyOfMethod(intrinsified);

        int trapsBefore = getPreconditionsTrapCount();
        boolean threw = false;
        Object observed = null;
        try {
            observed = m.invoke(null, args);
        } catch (InvocationTargetException e) {
            if (!(e.getCause() instanceof IndexOutOfBoundsException)) {
                throw new AssertionError("unexpected exception", e);
            }
            threw = true;
        }
        if (threw != oob) {
            throw new AssertionError(String.format("%s(%s): mismatching behavior", intrinsified, Arrays.toString(args)));
        }
        if (!threw && !expected.equals(observed)) {
            throw new AssertionError(String.format("expected %s, got %s", expected, observed));
        }
        if (getPreconditionsTrapCount() - trapsBefore != 1) {
            throw new AssertionError(String.format("%s(%s): expected exactly one uncommon trap",
                    intrinsified, Arrays.toString(args)));
        }
        assertIsNotCompiled(m);

        // compile and invoke again: the call site is no longer intrinsified, so there
        // are no more traps
        compile(m);
        trapsBefore = getPreconditionsTrapCount();
        threw = false;
        observed = null;
        try {
            observed = m.invoke(null, args);
        } catch (InvocationTargetException e) {
            if (!(e.getCause() instanceof IndexOutOfBoundsException)) {
                throw new AssertionError("unexpected exception", e);
            }
            threw = true;
        }
        if (threw != oob) {
            throw new AssertionError(String.format("%s(%s): mismatching behavior", intrinsified, Arrays.toString(args)));
        }
        if (!threw && !expected.equals(observed)) {
            throw new AssertionError(String.format("expected %s, got %s", expected, observed));
        }
        if (getPreconditionsTrapCount() - trapsBefore != 0) {
            throw new AssertionError(String.format("%s(%s): expected no trap after recompilation",
                    intrinsified, Arrays.toString(args)));
        }
        assertIsCompiled(m); // no more de-opt
    }

    private static void testCorrectness() throws Exception {
        // intrinsified method
        Method checkIndex = TestCheckIndexIntrinsics.class.getDeclaredMethod("checkIndex", int.class, int.class);
        Method checkFromToIndex = TestCheckIndexIntrinsics.class.getDeclaredMethod("checkFromToIndex", int.class, int.class, int.class);
        Method checkFromIndexSize = TestCheckIndexIntrinsics.class.getDeclaredMethod("checkFromIndexSize", int.class, int.class, int.class);

        Method checkIndexL = TestCheckIndexIntrinsics.class.getDeclaredMethod("checkIndexL", long.class, long.class);
        Method checkFromToIndexL = TestCheckIndexIntrinsics.class.getDeclaredMethod("checkFromToIndexL", long.class, long.class, long.class);
        Method checkFromIndexSizeL = TestCheckIndexIntrinsics.class.getDeclaredMethod("checkFromIndexSizeL", long.class, long.class, long.class);

        // unintrinsified ground truth
        Method unintrinsifiedCheckIndex = TestCheckIndexIntrinsics.class.getDeclaredMethod("unintrinsifiedCheckIndex", int.class, int.class);
        Method unintrinsifiedCheckFromToIndex = TestCheckIndexIntrinsics.class.getDeclaredMethod("unintrinsifiedCheckFromToIndex", int.class, int.class, int.class);
        Method unintrinsifiedCheckFromIndexSize = TestCheckIndexIntrinsics.class.getDeclaredMethod("unintrinsifiedCheckFromIndexSize", int.class, int.class, int.class);

        Method unintrinsifiedCheckIndexL = TestCheckIndexIntrinsics.class.getDeclaredMethod("unintrinsifiedCheckIndexL", long.class, long.class);
        Method unintrinsifiedCheckFromToIndexL = TestCheckIndexIntrinsics.class.getDeclaredMethod("unintrinsifiedCheckFromToIndexL", long.class, long.class, long.class);
        Method unintrinsifiedCheckFromIndexSizeL = TestCheckIndexIntrinsics.class.getDeclaredMethod("unintrinsifiedCheckFromIndexSizeL", long.class, long.class, long.class);

        testCheckIndexCorrectness(unintrinsifiedCheckIndex, checkIndex);
        testCheckIndexCorrectness(unintrinsifiedCheckIndexL, checkIndexL);

        testCheckFromToIndexCorrectness(unintrinsifiedCheckFromToIndex, checkFromToIndex);
        testCheckFromToIndexCorrectness(unintrinsifiedCheckFromToIndexL, checkFromToIndexL);

        testCheckFromIndexSizeCorrectness(unintrinsifiedCheckFromIndexSize, checkFromIndexSize);
        testCheckFromIndexSizeCorrectness(unintrinsifiedCheckFromIndexSizeL, checkFromIndexSizeL);
    }

    private static void testCheckIndexCorrectness(Method groundTruth, Method intrinsified) throws Exception {
        boolean testLongVariant = groundTruth.getReturnType() == long.class;

        long min = testLongVariant ? Long.MIN_VALUE : Integer.MIN_VALUE;
        long max = testLongVariant ? Long.MAX_VALUE : Integer.MAX_VALUE;
        long[][] inputs = new long[][] {
                { 0, 1 },
                { 2, 5 },
                { 9, 10 },
                { 0, max },
                { max - 1, max },

                // should throw:
                { -1, 5 }, // index < 0
                { 5, 5 },  // index == length
                { 6, 5 },  // index > length
                { 0, 0 },  // length = 0, no valid index
                { 2, -1 }, // length < 0
                { min, 5 },
                { 5, min },
                { max, max },
        };

        for (long[] input : inputs) {
            assertEqual(groundTruth, intrinsified, testLongVariant
                    ? new Object[] { input[0], input[1] }
                    : new Object[] { (int) input[0], (int) input[1] });
        }

        // a few randoms for good measure
        for (int i = 0; i < 100; i++) {
            assertEqual(groundTruth, intrinsified, testLongVariant
                    ? new Object[] { LONG_RNG.next(), LONG_RNG.next() }
                    : new Object[] { INT_RNG.next(), INT_RNG.next() });
        }
    }

    private static void testCheckFromToIndexCorrectness(Method groundTruth, Method intrinsified) throws Exception {
        boolean testLongVariant = groundTruth.getReturnType() == long.class;

        long min = testLongVariant ? Long.MIN_VALUE : Integer.MIN_VALUE;
        long max = testLongVariant ? Long.MAX_VALUE : Integer.MAX_VALUE;
        long[][] inputs = new long[][] {
                { 0, 0, 5 },
                { 0, 5, 5 },
                { 2, 4, 5 },
                { 5, 5, 5 },
                { 0, 0, 0 },
                { 0, max, max },
                { max, max, max },
                { max - 1, max, max },

                // should throw:
                { -1, 2, 5 }, // fromIndex < 0
                { 3, 2, 5 },  // fromIndex > toIndex (range inverted)
                { 2, 6, 5 },  // toIndex > length (out of bounds)
                { 2, 4, -1 }, // length < 0
                { 1, 0, 0 },  // Out of bounds for zero length
                { min, 5, 10 },
                { max, 0, max }
        };

        for (long[] input : inputs) {
            assertEqual(groundTruth, intrinsified, testLongVariant
                    ? new Object[] { input[0], input[1], input[2] }
                    : new Object[] { (int) input[0], (int) input[1], (int) input[2] });
        }

        // a few randoms for good measure
        for (int i = 0; i < 100; i++) {
            if (testLongVariant) {
                long from = LONG_RNG.next(), to = LONG_RNG.next(), length = LONG_RNG.next();
                assertEqual(groundTruth, intrinsified, new Object[] { from, to, length });
            } else {
                int from = INT_RNG.next(), to = INT_RNG.next(), length = INT_RNG.next();
                assertEqual(groundTruth, intrinsified, new Object[] { from, to, length });
            }
        }
    }

    private static void testCheckFromIndexSizeCorrectness(Method groundTruth, Method intrinsified) throws Exception {
        boolean testLongVariant = groundTruth.getReturnType() == long.class;

        long min = testLongVariant ? Long.MIN_VALUE : Integer.MIN_VALUE;
        long max = testLongVariant ? Long.MAX_VALUE : Integer.MAX_VALUE;
        long[][] inputs = new long[][] {
                { 0, 0, 5 },
                { 0, 5, 5 },
                { 2, 2, 5 },
                { 5, 0, 5 },
                { 0, 0, 0 },
                { 0, max, max },
                { max, 0, max },
                { max - 1, 1, max },

                // should throw:
                { -1, 2, 5 }, // fromIndex < 0
                { 2, -1, 5 }, // size < 0
                { 2, 4, 5 },  // fromIndex + size > length (2 + 4 = 6 > 5)
                { 6, 0, 5 },  // fromIndex > length
                { 2, 2, -1 }, // length < 0
                { min, 0, 0 },
                { 0, min, min },
                { 1, max, max },
                { max, 1, max },
                { max, max, max },
                { max / 2 + 1, max / 2 + 1, max },
                { max, min, max }
        };

        for (long[] input : inputs) {
            assertEqual(groundTruth, intrinsified, testLongVariant
                    ? new Object[] { input[0], input[1], input[2] }
                    : new Object[] { (int) input[0], (int) input[1], (int) input[2] });
        }

        // a few randoms for good measure
        for (int i = 0; i < 100; i++) {
            if (testLongVariant) {
                long from = LONG_RNG.next(), size = LONG_RNG.next(), length = LONG_RNG.next();
                assertEqual(groundTruth, intrinsified, new Object[] { from, size, length });
            } else {
                int from = INT_RNG.next(), size = INT_RNG.next(), length = INT_RNG.next();
                assertEqual(groundTruth, intrinsified, new Object[] { from, size, length });
            }
        }
    }
}
