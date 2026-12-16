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
 * @test id=normal
 * @bug 8353851
 * @key randomness
 * @summary Tests that control flow in LIR is recognized by the register allocator
 * @requires vm.compiler1.enabled
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class}
 */

/*
 * @test id=stress
 * @bug 8353851
 * @key randomness stress
 * @summary Tests that control flow in LIR is recognized by the register allocator
 * @requires vm.debug & vm.compiler1.enabled
 * @requires vm.gc == null & vm.gc.Parallel
 * @comment StressC1Spilling will fail with G1 and Shenandoah due to control flow in barriers
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 * @run driver ${test.main.class} stress
 */

package compiler.valhalla.valuetypes;

import java.util.Random;
import java.util.Set;

import jdk.internal.value.ValueClass;

import compiler.lib.ir_framework.*;
import jdk.test.lib.Asserts;
import jdk.test.lib.Utils;

public class TestFlatSpilling {
    private static final Random RANDOM = Utils.getRandomInstance();

    static value record Word(int word) {}
    static value class Empty { }
    static class Box {
        Word word;
        Box(Word word) {
            this.word = word;
        }
    }
    static class VolatileBox {
        volatile int guard;
        Word word;
        VolatileBox(int guard, Word word) {
            this.guard = guard;
            this.word = word;
        }
    }

    static final int ARRAY_LEN = 512;
    static Word[] words;
    static Object[] nullFreeWords;
    static Object[] objs;

    static {
        words = new Word[ARRAY_LEN];
        nullFreeWords = ValueClass.newNullRestrictedAtomicArray(Word.class, ARRAY_LEN, new Word(0));
        objs = new Object[ARRAY_LEN];

        for (int i = 0; i < ARRAY_LEN; i++) {
            words[i] = new Word(RANDOM.nextInt());
            nullFreeWords[i] = new Word(RANDOM.nextInt());
            objs[i] = new Object();
        }
    }

    static volatile int sink; // Something to side-effect into

    @DontInline
    static void call() { sink++; }

    static void mayThrow(boolean fail) {
        if (fail) {
            throw new RuntimeException("for testing purposes, should be caught by the test");
        }
    }

    public static void main(String[] args) {
        TestFramework tf = new TestFramework();
        tf.addFlags("--enable-preview",
                    "--add-exports", "java.base/jdk.internal.value=ALL-UNNAMED",
                    "-XX:+UnlockDiagnosticVMOptions", "-XX:+UnlockExperimentalVMOptions",
                    "-XX:+UseFieldFlattening", "-XX:+UseArrayFlattening",
                    "-XX:+UseNullableAtomicValueFlattening",
                    "-XX:+UseNullFreeAtomicValueFlattening",
                    "-XX:+UseNullFreeNonAtomicValueFlattening"
        );
        // We do not need profiling for C1, so we can drastically reduce warmup.
        tf.setDefaultWarmup(1);
        if (args.length > 0 && args[0].equals("stress")) {
            tf.addFlags("-XX:+StressC1Spilling", "-XX:+UseParallelGC");
        }
        // For now, only test C1. Otherwise this triggers JDK-8388836.
        tf.addCrossProductScenarios(Set.of("-XX:TieredStopAtLevel=1",
                                           "-XX:TieredStopAtLevel=2",
                                           "-XX:TieredStopAtLevel=3"
                                          ));
        tf.start();
    }

    static final int SPARSE_CASE1 = -1234;
    static final int SPARSE_CASE2 = 2;
    static final int SPARSE_CASE3 = 0xcafe;
    static int getSparseSwitchValue() {
        int n = RANDOM.nextInt();
        return switch (n % 4) {
            case 0 -> SPARSE_CASE1;
            case 1 -> SPARSE_CASE2;
            case 2 -> SPARSE_CASE3;
            default -> n;
        };
    };

    @ForceInline
    static Word[] makeFlatArray(Word[] ary) {
        Word[] reallyFlat = new Word[ARRAY_LEN];
        System.arraycopy(ary, 0, reallyFlat, 0, ARRAY_LEN);
        return reallyFlat;
    }

    @Run(test = { "testFlatFieldStoreEntry",            "testFlatFieldStoreBranchTarget",
                  "testFlatFieldStoreMerge",            "testFlatFieldStoreBeforeIf",
                  "testFlatFieldStoreDiamond",          "testFlatFieldStoreTableSwitch",
                  "testFlatFieldStoreLookupSwitch",     "testFlatFieldStoreSwitchMerge",
                  "testFlatFieldStoreLoopHeader",       "testFlatFieldStoreLoopBody",
                  "testFlatFieldStoreBeforeBackedge",   "testFlatFieldStoreNestedLoop",
                  "testFlatFieldStoreTry",              "testFlatFieldStoreExceptional",
                  "testFlatFieldStoreExceptionalMerge", "testFlatFieldStoreSynchronized",
                  "testFlatFieldStoreBeforeCall",       "testFlatFieldStoreAfterCall",
                  "testFlatFieldStoreInCtor",           "testFlatFieldStoreRecursive",
                  "testFlatFieldStoreVolatile",         "testFlatFieldStoreSubstCheck",
                  "testKnownFlatArrayEntry",            "testUnknownFlatArrayEntry",
                  "testKnownFlatArrayBranchTarget",     "testUnknownFlatArrayBranchTarget",
                  "testKnownFlatArrayMerge",            "testUnknownFlatArrayMerge",
                  "testKnownFlatArrayDiamond",          "testUnknownFlatArrayDiamond",
                  "testKnownFlatArrayTableSwitch",      "testUnknownFlatArrayTableSwitch",
                  "testKnownFlatArrayLookupSwitch",     "testUnknownFlatArrayLookupSwitch",
                  "testKnownFlatArraySwitchMerge",      "testUnknownFlatArraySwitchMerge",
                  "testKnownFlatArrayLoop",             "testUnknownFlatArrayLoop",
                  "testKnownFlatArrayNestedLoops",      "testUnknownFlatArrayNestedLoops",
                  "testKnownFlatArrayTry",              "testUnknownFlatArrayTry",
                  "testKnownFlatArrayMultiCatch",       "testUnknownFlatArrayMultiCatch",
                  "testKnownFlatArrayExceptional",      "testUnknownFlatArrayExceptional",
                  "testKnownFlatArrayExceptionalMerge", "testUnknownFlatArrayExceptionalMerge",
                  "testMixed",
                })
    static void run() {
        boolean flag = RANDOM.nextBoolean();
        int someInt = RANDOM.nextInt();
        int idx = RANDOM.nextInt(2, ARRAY_LEN - 2);
        Box box = new Box(new Word(RANDOM.nextInt()));
        Word w1 = new Word(RANDOM.nextInt());
        Word w2 = new Word(RANDOM.nextInt());
        Word w3 = new Word(RANDOM.nextInt());

        int res = 0;
        testFlatFieldStoreEntry(box, w1);
        Asserts.assertEQ(w1, box.word);
        res = testFlatFieldStoreBranchTarget(box, w2, flag);
        Asserts.assertEQ(flag ? 1 : 0, res);
        Asserts.assertEQ(flag ? w2 : w1, box.word);
        testFlatFieldStoreMerge(box, w1, w3, flag);
        Asserts.assertEQ(flag ? w1 : w3, box.word);
        res = testFlatFieldStoreBeforeIf(box, w1);
        Asserts.assertEQ(box.word.word, res);
        testFlatFieldStoreDiamond(box, w1, w2, flag);
        Asserts.assertEQ(flag ? w1 : w2, box.word);
        testFlatFieldStoreTableSwitch(box, w1, someInt % 3);
        testFlatFieldStoreLookupSwitch(box, w1, w2, w3, getSparseSwitchValue());
        testFlatFieldStoreSwitchMerge(box, w1, w2, w3, someInt % 3);
        testFlatFieldStoreLoopHeader(box, idx);
        Asserts.assertEQ(idx, box.word.word);
        testFlatFieldStoreLoopBody(box, idx);
        Asserts.assertEQ(idx - 1, box.word.word);
        testFlatFieldStoreBeforeBackedge(box, idx);
        Asserts.assertEQ(idx - 1, box.word.word);
        testFlatFieldStoreNestedLoop(box, idx);
        res = testFlatFieldStoreTry(box, w2);
        Asserts.assertEQ(1, res);
        Asserts.assertEQ(w2, box.word);
        res = testFlatFieldStoreExceptional(box, w1, w3, flag);
        Asserts.assertEQ(flag ? -1 : 1, res);
        Asserts.assertEQ(flag ? w3 : w1, box.word);
        testFlatFieldStoreExceptionalMerge(box, w3, w1, flag);
        Asserts.assertEQ(flag ? w1 : w3, box.word);
        testFlatFieldStoreSynchronized(box, w2);
        Asserts.assertEQ(w2, box.word);
        testFlatFieldStoreBeforeCall(box, w3);
        Asserts.assertEQ(w3, box.word);
        testFlatFieldStoreAfterCall(box, w1);
        Asserts.assertEQ(w1, box.word);
        TestCtor ctorRes = testFlatFieldStoreInCtor(w3);
        Asserts.assertEQ(w3, ctorRes.word);
        box.word = new Word(flag ? -1234 : 0x123);
        testFlatFieldStoreRecursive(box);
        Asserts.assertEQ(0, box.word.word);
        res = testFlatFieldStoreVolatile(new VolatileBox(someInt, w3), w1, w2);
        Asserts.assertEQ(someInt + 1, res);
        testFlatFieldStoreSubstCheck(box, w2, flag ? w1 : w2);
        Asserts.assertEQ(flag ? w1 : w2, box.word);

        testKnownFlatArrayEntry(words, idx);
        res = testKnownFlatArrayBranchTarget(words, idx, flag);
        Asserts.assertEQ(flag ? words[0].word : words[1].word, res);
        res = testKnownFlatArrayMerge(words, idx, flag);
        Asserts.assertEQ(flag ? words[0].word : words[1].word, res);
        res = testKnownFlatArrayDiamond(words, w2, idx, flag);
        Asserts.assertEQ(flag ? words[idx].word : w2.word, res);
        testKnownFlatArrayTableSwitch(words, w3, idx);
        testKnownFlatArrayLookupSwitch(words, w1, w2, w3, idx);
        testKnownFlatArraySwitchMerge(words, w2, w3, idx);
        testKnownFlatArrayLoop(words, w2);
        testKnownFlatArrayNestedLoops(words);
        testKnownFlatArrayTry(words, idx);
        res = testKnownFlatArrayMultiCatch(words, idx, flag);
        if (flag) {
            Asserts.assertEQ(-1, res);
        }
        res = testKnownFlatArrayExceptional(words, idx, flag);
        Asserts.assertEQ(flag ? -1 : 1, res);
        testKnownFlatArrayExceptionalMerge(words, idx, flag);

        // For unknown flat arrays we need to vary the input types so profiling does not find us out.
        Object[] uary;
        Object o1;
        Object o2;
        Object o3;
        if (someInt % 3 == 0) {
            uary = nullFreeWords;
            o1 = w1;
            o2 = w2;
            o3 = w3;
        } else if (someInt % 3 == 1) {
            uary = words;
            o1 = w1;
            o2 = w2;
            o3 = w2;
        } else {
            uary = objs;
            o1 = new Object();
            o2 = new Object();
            o3 = new Object();
        }
        testUnknownFlatArrayEntry(uary, idx);
        Asserts.assertEQ(uary[idx+1], uary[idx]);
        Object resObj = testUnknownFlatArrayBranchTarget(uary, idx, flag);
        Asserts.assertEQ(flag ? uary[0] : uary[1], resObj);
        Asserts.assertEQ(flag ? uary[idx-1] : uary[idx+1], uary[idx]);
        resObj = testUnknownFlatArrayMerge(uary, idx, flag);
        Asserts.assertEQ(flag ? uary[0] : uary[1], uary[idx]);
        Asserts.assertEQ(flag ? uary[0] : uary[1], resObj);
        resObj = testUnknownFlatArrayDiamond(uary, o2, idx, flag);
        Asserts.assertEQ(flag ? uary[idx] : o2, resObj);
        Asserts.assertEQ(uary[idx], resObj);
        testUnknownFlatArrayTableSwitch(uary, o1, idx);
        testUnknownFlatArrayLookupSwitch(uary, o1, o2, o3, idx);
        testUnknownFlatArraySwitchMerge(uary, o3, idx);
        testUnknownFlatArrayLoop(uary, o2);
        testUnknownFlatArrayNestedLoops(uary);
        testUnknownFlatArrayTry(uary, idx);
        Asserts.assertEQ(uary[idx], uary[idx-1]);
        res = testUnknownFlatArrayMultiCatch(uary, idx, flag);
        if (flag) {
            Asserts.assertEQ(-1, res);
        }
        res = testUnknownFlatArrayExceptional(uary, idx, flag);
        Asserts.assertEQ(flag ? -1 : 1, res);
        Asserts.assertEQ(flag ? uary[idx+1] : uary[idx-1], uary[idx]);
        testUnknownFlatArrayExceptionalMerge(uary, idx, flag);
        Asserts.assertEQ(flag ? uary[idx-1] : uary[idx+1], uary[0]);
        Asserts.assertEQ(flag ? uary[idx+1] : uary[idx-1], uary[idx]);
        testMixed(box, words, uary, idx);
    }

    @Test
    static void testFlatFieldStoreEntry(Box box, Word word) {
        box.word = word;
    }

    @Test
    static int testFlatFieldStoreBranchTarget(Box box, Word word, boolean flag) {
        if (flag) {
            box.word = word;
            return 1;
        }
        return 0;
    }

    @Test
    static void testFlatFieldStoreMerge(Box box, Word w1, Word w2, boolean flag) {
        box.word = flag ? w1 : w2;
    }


    @Test
    static int testFlatFieldStoreBeforeIf(Box box, Word word) {
        box.word = word;
        return word == null ? 0 : word.word;
    }

    @Test
    static int testFlatFieldStoreDiamond(Box box, Word w1, Word w2, boolean flag) {
        if (flag) {
            box.word = w1;
        } else {
            box.word = w2;
        }
        return box.word.word;
    }

    @Test
    static int testFlatFieldStoreTableSwitch(Box box, Word word, int key) {
        switch (key) {
            case 0:
                box.word = word;
                return 1;
            case 1:
                return 12;
            case 2:
                return 123;
            default:
                box.word = null;
                return 1234;
        }
    }

    @Test
    static int testFlatFieldStoreLookupSwitch(Box box, Word w1, Word w2, Word w3, int key) {
        switch (key) {
            case SPARSE_CASE1:
                box.word = w1;
                return 1;
            case SPARSE_CASE2:
                box.word = w3;
                return 12;
            case SPARSE_CASE3:
                box.word = w2;
                return 123;
            default:
                box.word = null;
                return 1234;
        }
    }

    @Test
    static int testFlatFieldStoreSwitchMerge(Box box, Word w1, Word w2, Word w3, int key) {
        Word merged = switch (key) {
            case 0 -> w1;
            case 1 -> w2;
            case 2 -> w3;
            default -> w1;
        };
        box.word = merged;
        return box.word.word;
    }

    @Test
    static void testFlatFieldStoreLoopHeader(Box box, int n) {
        for (box.word = new Word(0); box.word.word < n; box.word = new Word(box.word.word + 1)) {
            sink += box.word.word;
        }
    }

    @Test
    static void testFlatFieldStoreLoopBody(Box box, int n) {
        for (int i = 0; i < n; i++) {
            box.word = new Word(i);
            sink += i;
        }
    }

    @Test
    static void testFlatFieldStoreBeforeBackedge(Box box, int n) {
        for (int i = 0; i < n; i++) {
            sink += i;
            box.word = new Word(i);
        }
    }

    @Test
    static void testFlatFieldStoreNestedLoop(Box box, int n) {
        for (int i = 0; i < n; i++) {
            for (int j = 0; i + j < n; j++) {
                box.word = new Word(j - sink--);
            }
        }
    }

    @Test
    static int testFlatFieldStoreTry(Box box, Word word) {
        try {
            box.word = word;
            return 1;
        } catch (RuntimeException e) {
            return -1;
        }
    }

    @Test
    static int testFlatFieldStoreExceptional(Box box, Word w1, Word w2, boolean flag) {
        try {
            mayThrow(flag);
            box.word = w1;
            return 1;
        } catch (RuntimeException e) {
            box.word = w2;
            return -1;
        }
    }

    @Test
    static void testFlatFieldStoreExceptionalMerge(Box box, Word w1, Word w2, boolean flag) {
        Word merged = null;
        try {
            mayThrow(flag);
            merged = w1;
        } catch (RuntimeException e) {
            merged = w2;
        } finally {
            box.word = merged;
        }
    }

    @Test
    static void testFlatFieldStoreSynchronized(Box box, Word word) {
        synchronized (box) {
            box.word = word;
        }
    }

    @Test
    static void testFlatFieldStoreBeforeCall(Box box, Word word) {
        box.word = word;
        call();
    }

    @Test
    static void testFlatFieldStoreAfterCall(Box box, Word word) {
        call();
        box.word = word;
    }

    static final class TestCtor {
        Word word;
        TestCtor(Word word) {
            this.word = word;
        }
    }

    @Test
    static TestCtor testFlatFieldStoreInCtor(Word word) {
        return new TestCtor(word);
    }

    @Test
    static void testFlatFieldStoreRecursive(Box box) {
        if (box.word.word == 0) {
            return;
        } else if (box.word.word < 0) {
            box.word = new Word(box.word.word + 1);
        } else {
            box.word = new Word(box.word.word - 1);
        }
        testFlatFieldStoreRecursive(box);
    }

    @Test
    static int testFlatFieldStoreVolatile(VolatileBox box, Word w1, Word w2) {
        int i = box.guard;
        box.word = w1;
        box.guard = i + 1;
        box.word = w2;
        return box.guard;
    }

    @Test
    static void testFlatFieldStoreSubstCheck(Box box, Word w1, Word w2) {
        box.word = w1 == w2 ? w1 : w2;
    }

    @Test
    static void testKnownFlatArrayEntry(Word[] aryArg, int idx) {
        Word[] ary = makeFlatArray(aryArg);
        ary[idx] = ary[idx + 1];
    }

    @Test
    static void testUnknownFlatArrayEntry(Object[] ary, int idx) {
        ary[idx] = ary[idx + 1];
    }

    @Test
    static int testKnownFlatArrayBranchTarget(Word[] aryArg, int idx, boolean flag) {
        Word[] ary = makeFlatArray(aryArg);
        if (flag) {
            ary[idx] = new Word(idx);
            return ary[0].word;
        } else {
            return ary[1].word;
        }
    }

    @Test
    static Object testUnknownFlatArrayBranchTarget(Object[] ary, int idx, boolean flag) {
        if (flag) {
            ary[idx] = ary[idx - 1];
            return ary[0];
        } else {
            return ary[1];
        }
    }

    @Test
    static int testKnownFlatArrayMerge(Word[] aryArg, int idx, boolean flag) {
        Word[] ary = makeFlatArray(aryArg);
        ary[idx] = flag ? ary[0] : ary[1];
        return ary[idx].word;
    }

    @Test
    static Object testUnknownFlatArrayMerge(Object[] ary, int idx, boolean flag) {
        ary[idx] = flag ? ary[0] : ary[1];
        return ary[idx];
    }

    @Test
    static int testKnownFlatArrayDiamond(Word[] aryArg, Word word, int idx, boolean flag) {
        Word[] ary = makeFlatArray(aryArg);
        Word result;
        if (flag) {
            result = ary[idx];
        } else {
            result = word;
            ary[idx] = word;
        }
        return result.word;
    }

    @Test
    static Object testUnknownFlatArrayDiamond(Object[] ary, Object word, int idx, boolean flag) {
        Object result;
        if (flag) {
            result = ary[idx];
        } else {
            result = word;
            ary[idx] = word;
        }
        return result;
    }

    @Test
    static int testKnownFlatArrayTableSwitch(Word[] aryArg, Word w1, int idx) {
        Word[] ary = makeFlatArray(aryArg);
        switch (ary[idx].word % 4) {
            case 0:
                ary[idx] = w1;
                return 1;
            case 1:
                ary[idx + 1] = w1;
                return 12;
            case 2:
                ary[idx - 1] = w1;
                return 123;
            default:
                return 1234;
        }
    }

    @Test
    static int testUnknownFlatArrayTableSwitch(Object[] ary, Object w1, int idx) {
        switch (ary[idx]) {
            case Word(int w) when w == 0:
                ary[idx] = w1;
                return 1;
            case Word(int w) when w == 1:
                ary[idx + 1] = w1;
                return 12;
            case Word(int w) when w == 2:
                ary[idx - 1] = w1;
                return 123;
            default:
                return 1234;
        }
    }

    @Test
    static void testKnownFlatArrayLookupSwitch(Word[] aryArg, Word w1, Word w2, Word w3, int idx) {
        Word[] ary = makeFlatArray(aryArg);
        switch (ary[idx].word) {
            case -1234 -> ary[idx] = w1;
            case 0 -> ary[idx] = w2;
            case 123 -> ary[idx] = w3;
            default -> ary[idx] = ary[idx - 1];
        }
    }

    @Test
    static void testUnknownFlatArrayLookupSwitch(Object[] ary, Object w1, Object w2, Object w3, int idx) {
        switch (ary[idx]) {
            case Word(int w) when w < -1234 -> ary[idx] = w1;
            case Word(int w) when w == 0 -> ary[idx] = w2;
            case Word(int w) when w >= 123 -> ary[idx] = w3;
            default -> ary[idx] = ary[idx - 1];
        }
    }

    @Test
    static void testKnownFlatArraySwitchMerge(Word[] aryArg, Word w1, Word w2, int idx) {
        Word[] ary = makeFlatArray(aryArg);
        ary[idx] = switch (ary[idx].word % 4) {
            case 0 -> w1;
            case 1 -> w2;
            case 2 -> ary[idx - 1];
            default -> ary[idx + 1];
        };
    }

    @Test
    static void testUnknownFlatArraySwitchMerge(Object[] ary, Object w1, int idx) {
        ary[idx] = switch (ary[idx]) {
            case Word(int w) when w % 3 == 0 -> ary[0];
            case Word(int w) when w % 3 == 1 -> ary[1];
            case Object o -> w1;
        };
    }

    @Test
    static void testKnownFlatArrayLoop(Word[] aryArg, Word w1) {
        Word[] ary = makeFlatArray(aryArg);
        for (int i = 2; i < ARRAY_LEN - 2; ary[0] = w1, i++) {
            ary[i] = w1;
            sink += 2;
            ary[i - 1] = ary[i + 1];
        }
    }

    @Test
    static void testUnknownFlatArrayLoop(Object[] ary, Object o) {
        for (int i = 2; i < ARRAY_LEN - 2 && !(ary[i] instanceof Word w && w.word > 0xcafe); i++) {
            ary[i] = o;
            sink += 3;
            ary[i - 1] = ary[i + 1];
        }
    }

    @Test
    static void testKnownFlatArrayNestedLoops(Word[] aryArg) {
        Word[] ary = makeFlatArray(aryArg);
        for (int i = 0; i < ARRAY_LEN; i++) {
            for (int j = 2; i + j < ARRAY_LEN / 4; j++) {
                ary[j] = ary[i];
                sink += 1;
            }
        }
    }

    @Test
    static void testUnknownFlatArrayNestedLoops(Object[] ary) {
        for (int i = 0; i < ARRAY_LEN; i++) {
            for (int j = 0; i + j < ARRAY_LEN / 4; j++) {
                sink += 1;
                ary[j] = ary[i];
            }
        }
    }

    @Test
    static int testKnownFlatArrayTry(Word[] aryArg, int idx) {
        Word[] ary = makeFlatArray(aryArg);
        try {
            ary[idx] = ary[idx - 1];
            return 1;
        } catch (RuntimeException e) {
            return -1;
        }
    }

    @Test
    static int testUnknownFlatArrayTry(Object[] ary, int idx) {
        try {
            ary[idx] = ary[idx - 1];
            return 1;
        } catch (RuntimeException e) {
            return -1;
        }
    }

    @Test
    static int testKnownFlatArrayMultiCatch(Word[] aryArg, int idx, boolean flag) {
        Word[] ary = makeFlatArray(aryArg);
        try {
            mayThrow(flag);
            ary[idx + 10] = ary[idx - 10];
            return 1;
        } catch (NullPointerException e) {
            return 2;
        } catch (ArrayIndexOutOfBoundsException e) {
            return 3;
        } catch (ArrayStoreException e) {
            return 4;
        } catch (RuntimeException e) {
            return -1;
        }
    }

    @Test
    static int testUnknownFlatArrayMultiCatch(Object[] ary, int idx, boolean flag) {
        try {
            mayThrow(flag);
            ary[idx + 10] = ary[idx - 10];
            return 1;
        } catch (NullPointerException e) {
            return 2;
        } catch (ArrayIndexOutOfBoundsException e) {
            return 3;
        } catch (ArrayStoreException e) {
            return 4;
        } catch (RuntimeException e) {
            return -1;
        }
    }

    @Test
    static int testKnownFlatArrayExceptional(Word[] aryArg, int idx, boolean flag) {
        Word[] ary = makeFlatArray(aryArg);
        try {
            mayThrow(flag);
            ary[idx] = ary[idx - 1];
            return 1;
        } catch (RuntimeException e) {
            ary[idx] = ary[idx + 1];
            return -1;
        }
    }

    @Test
    static int testUnknownFlatArrayExceptional(Object[] ary, int idx, boolean flag) {
        try {
            mayThrow(flag);
            ary[idx] = ary[idx - 1];
            return 1;
        } catch (RuntimeException e) {
            ary[idx] = ary[idx + 1];
            return -1;
        }
    }

    @Test
    static void testKnownFlatArrayExceptionalMerge(Word[] aryArg, int idx, boolean flag) {
        Word[] ary = makeFlatArray(aryArg);
        Word merged = null;
        try {
            mayThrow(flag);
            ary[idx] = ary[idx - 1];
            merged = ary[idx + 1];
        } catch (RuntimeException e) {
            ary[idx] = ary[idx + 1];
            merged = ary[idx - 1];
        } finally {
            ary[0] = merged;
        }
    }

    @Test
    static void testUnknownFlatArrayExceptionalMerge(Object[] ary, int idx, boolean flag) {
        Object merged = null;
        try {
            mayThrow(flag);
            ary[idx] = ary[idx - 1];
            merged = ary[idx + 1];
        } catch (RuntimeException e) {
            ary[idx] = ary[idx + 1];
            merged = ary[idx - 1];
        } finally {
            ary[0] = merged;
        }
    }

    @Test
    static void testMixed(Box box, Word[] knownArg, Object[] unknown, int idx) {
        Word[] known = makeFlatArray(knownArg);
        unknown[idx + 1] = box.word;
        if (unknown[idx] instanceof Word w) {
            known[idx - 1] = w;
            box.word = w;
        } else {
            known[idx - 1] = box.word;
            box.word = known[idx];
        }
    }
}
