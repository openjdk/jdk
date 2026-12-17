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


package compiler.valhalla.valuetypes;

import jdk.test.lib.Asserts;
import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.process.ProcessTools;

import java.lang.management.ManagementFactory;
import java.lang.management.RuntimeMXBean;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.ArrayList;
import java.util.List;

import jdk.internal.value.ValueClass;

/*
 * @test
 * @summary Test creation of nullable arrays of value object with C1
 * @library /testlibrary /test/lib
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *
 * @library /test/lib
 *
 * @requires vm.flagless
 * @requires os.simpleArch=="x64" | os.simpleArch=="aarch64" | os.simpleArch=="s390x" | os.simpleArch=="riscv64" | os.simpleArch=="ppc64" | os.simpleArch=="ppc64le"
 * @requires vm.compiler1.enabled
 *
 * @run driver compiler.valhalla.valuetypes.TestC1ArrayCreation
 */

public class TestC1ArrayCreation {
    public static boolean UninitializedValueClassInitialized = false;

    public static void run(List<String> baseArgs, List<String> opt, String testName) throws Exception {

        List<String> args = new ArrayList<String>();
        args.addAll(baseArgs);
        args.addAll(opt);
        args.add(Tests.class.getName());
        args.add(testName);

        ProcessBuilder pb = ProcessTools.createLimitedTestJavaProcessBuilder(args);

        OutputAnalyzer analyzer = new OutputAnalyzer(pb.start());

        analyzer.shouldHaveExitValue(0);
        if (opt.contains("-XX:+PatchALot")) return;
        if (opt.contains("-XX:-UseSlowPath")) return;
        if (testName.contains("noinline")) return;
        if (testName.contains("newNullableAtomicArray")) {
            analyzer.shouldContain("jdk.internal.value.ValueClass::newNullableAtomicArray0 (0 bytes)   intrinsic");
        } else if (testName.contains("newReferenceArray")) {
            analyzer.shouldContain("jdk.internal.value.ValueClass::newReferenceArray0 (0 bytes)   intrinsic");
        }
    }

    public static void main(String[] args) throws Exception {
        Class c = Tests.class;
        Method tests[] = c.getMethods();
        List<String> baseArguments = new ArrayList<>(List.of("-XX:+IgnoreUnrecognizedVMOptions", "--enable-preview", "-XX:TieredStopAtLevel=1",
            "-Xbatch", "-XX:+PrintCompilation", "-XX:+UnlockDiagnosticVMOptions", "-XX:+PrintInlining", "--add-exports", "java.base/jdk.internal.value=ALL-UNNAMED"));
        List<List<String>> config = new ArrayList<List<String>>(5);
        config.add(new ArrayList<String>());
        config.add(new ArrayList<String>(List.of("-XX:-UseArrayFlattening")));
        config.add(new ArrayList<String>(List.of("-XX:+PatchALot")));
        config.add(new ArrayList<String>(List.of("-XX:+DeoptimizeALot", "-XX:-UseTLAB")));
        config.add(new ArrayList<String>(List.of("-XX:-UseSlowPath")));
        for (int i = 0; i < config.size(); i++) {
            for (Method m : tests) {
                if (Modifier.isStatic(m.getModifiers()) && m.getName().startsWith("test_")) {
                    run(baseArguments, config.get(i), m.getName());
                }
            }
        }
    }

    static class Tests {

        final static int ARRAY_SIZE = 10;
        static int INVALID_ARRAY_SIZE = -1;
        static boolean ARRAY_FLATTENING_ENABLED;
        static Class<?> nullClass = null;

        static value class ByteValue {
            byte b = 0;
        }
        static value class ShortValue {
            short s = 0;
        }

        static value class IntValue {
            int i = 0;
        }

        static value class FloatValue {
            float f = 0.0f;
        }

        static value class LongValue { // Not expected to be flattened in a nullable array
            long l = 0L;
        }

        static value class UninitializedValueClass {  // Do not initialize or instantiate
            static {
                TestC1ArrayCreation.UninitializedValueClassInitialized = true;
            }
            byte b = 0;
        }

        public static void main(final String[] args) throws Exception {
            RuntimeMXBean runtimeMxBean = ManagementFactory.getRuntimeMXBean();
            List<String> vmArguments = runtimeMxBean.getInputArguments();
            ARRAY_FLATTENING_ENABLED = !vmArguments.contains("-XX:-UseArrayFlattening");

            Class c = Tests.class;
            Method test = c.getMethod(args[0]);
            for (int i = 0; i < 10_000; i++) {
                test.invoke(null);
            }
        }

        static void checkArray(Object[] array, boolean flat, boolean nullable, boolean atomic) {
            if (ARRAY_FLATTENING_ENABLED) {
                Asserts.assertEQ(ValueClass.isFlatArray(array), flat);
            } else {
                Asserts.assertEQ(ValueClass.isFlatArray(array), false);
            }
            Asserts.assertEQ(ValueClass.isNullRestrictedArray(array), !nullable);
            Asserts.assertEQ(ValueClass.isAtomicArray(array), atomic);
            for (Object o : array) {
                Asserts.assertNull(o);
            }
        }

        public static void test_0_anewarray() {
            var array = new Object[ARRAY_SIZE];
            checkArray(array, false, true, true);
        }

        public static void test_1_anewarray() {
            try {
                var array = new Object[INVALID_ARRAY_SIZE];
            } catch(NegativeArraySizeException e) {
                return; // expected
            }
            Asserts.fail("No NASE thrown");
        }

        public static void test_2_anewarray_flat() {
            var array = new ByteValue[ARRAY_SIZE];
            checkArray(array, true, true, true);
            array[0] = new ByteValue();
        }

        public static void test_3_anewarray_flat() {
            try {
                var array = new ByteValue[INVALID_ARRAY_SIZE];
            } catch(NegativeArraySizeException e) {
                return; // expected
            }
            Asserts.fail("No NASE thrown");
        }

        public static void test_4_anewarray_flat() {
            var array = new ShortValue[ARRAY_SIZE];
            checkArray(array, true, true, true);
            array[0] = new ShortValue();
        }

        public static void test_5_anewarray_flat() {
            try {
                var array = new ShortValue[INVALID_ARRAY_SIZE];
            } catch(NegativeArraySizeException e) {
                return; // expected
            }
            Asserts.fail("No NASE thrown");
        }

        public static void test_6_anewarray_flat() {
            var array = new IntValue[ARRAY_SIZE];
            checkArray(array, true, true, true);
            array[0] = new IntValue();
        }

        public static void test_7_anewarray_flat() {
            try {
                var array = new IntValue[INVALID_ARRAY_SIZE];
            } catch(NegativeArraySizeException e) {
                return; // expected
            }
            Asserts.fail("No NASE thrown");
        }

        public static void test_8_anewarray_flat() {
            var array = new FloatValue[ARRAY_SIZE];
            checkArray(array, true, true, true);
            array[0] = new FloatValue();
        }

        public static void test_9_anewarray_flat() {
            try {
                var array = new FloatValue[INVALID_ARRAY_SIZE];
            } catch(NegativeArraySizeException e) {
                return; // expected
            }
            Asserts.fail("No NASE thrown");
        }

        public static void test_10_anewarray() {
            var array = new LongValue[ARRAY_SIZE];
            checkArray(array, false, true, true);
            array[0] = new LongValue();
        }

        public static void test_11_anewarray() {
            try {
                var array = new LongValue[INVALID_ARRAY_SIZE];
            } catch(NegativeArraySizeException e) {
                return; // expected
            }
            Asserts.fail("No NASE thrown");
        }

        public static void test_12_newNullableAtomicArray_flat() {
            ByteValue[] array = (ByteValue[])ValueClass.newNullableAtomicArray(ByteValue.class, ARRAY_SIZE);
            checkArray(array, true, true, true);
            array[0] = new ByteValue();
        }

        public static void test_13_newNullableAtomicArray_flat() {
            try {
                ByteValue[] array = (ByteValue[])ValueClass.newNullableAtomicArray(ByteValue.class, INVALID_ARRAY_SIZE);
            } catch(NegativeArraySizeException e) {
                return; // expected
            }
            Asserts.fail("No NASE thrown");
        }

        public static void test_14_newNullableAtomicArray_flat() {
            ShortValue[] array = (ShortValue[])ValueClass.newNullableAtomicArray(ShortValue.class, ARRAY_SIZE);
            checkArray(array, true, true, true);
            array[0] = new ShortValue();
        }

        public static void test_15_newNullableAtomicArray_flat() {
            IntValue[] array = (IntValue[])ValueClass.newNullableAtomicArray(IntValue.class, ARRAY_SIZE);
            checkArray(array, true, true, true);
            array[0] = new IntValue();
        }

        public static void test_16_newNullableAtomicArray_flat() {
            FloatValue[] array = (FloatValue[])ValueClass.newNullableAtomicArray(FloatValue.class, ARRAY_SIZE);
            checkArray(array, true, true, true);
            array[0] = new FloatValue();
        }

        public static void test_17_newNullableAtomicArray() {
            LongValue[] array = (LongValue[])ValueClass.newNullableAtomicArray(LongValue.class, ARRAY_SIZE);
            checkArray(array, false, true, true);
            array[0] = new LongValue();
        }

        public static void test_18_newReferenceArray_flat() {
            ByteValue[] array = (ByteValue[])ValueClass.newReferenceArray(ByteValue.class, ARRAY_SIZE);
            checkArray(array, false, true, true);
            array[0] = new ByteValue();
        }

        public static void test_19_newReferenceArray_flat() {
            try {
                ByteValue[] array = (ByteValue[])ValueClass.newReferenceArray(ByteValue.class, INVALID_ARRAY_SIZE);
            } catch(NegativeArraySizeException e) {
                return; // expected
            }
            Asserts.fail("No NASE thrown");
        }

        public static void test_20_newReferenceArray_flat() {
            ShortValue[] array = (ShortValue[])ValueClass.newReferenceArray(ShortValue.class, ARRAY_SIZE);
            checkArray(array, false, true, true);
            array[0] = new ShortValue();
        }

        public static void test_21_newReferenceArray_flat() {
            IntValue[] array = (IntValue[])ValueClass.newReferenceArray(IntValue.class, ARRAY_SIZE);
            checkArray(array, false, true, true);
            array[0] = new IntValue();
        }

        public static void test_22_newReferenceArray_flat() {
            FloatValue[] array = (FloatValue[])ValueClass.newReferenceArray(FloatValue.class, ARRAY_SIZE);
            checkArray(array, false, true, true);
            array[0] = new FloatValue();
        }

        public static void test_23_newReferenceArray() {
            LongValue[] array = (LongValue[])ValueClass.newReferenceArray(LongValue.class, ARRAY_SIZE);
            checkArray(array, false, true, true);
            array[0] = new LongValue();
        }

        public static void test_24_anewarray_uninitialized() {
            Asserts.assertFalse(TestC1ArrayCreation.UninitializedValueClassInitialized);
            var array = new UninitializedValueClass[ARRAY_SIZE];
            checkArray(array, true, true, true);
            Asserts.assertFalse(TestC1ArrayCreation.UninitializedValueClassInitialized);
        }

        public static void test_25_newNullableAtomicArray_uninitialized() {
            Asserts.assertFalse(TestC1ArrayCreation.UninitializedValueClassInitialized);
            UninitializedValueClass[] array = (UninitializedValueClass[])ValueClass.newNullableAtomicArray(UninitializedValueClass.class, ARRAY_SIZE);
            checkArray(array, true, true, true);
            Asserts.assertFalse(TestC1ArrayCreation.UninitializedValueClassInitialized);
        }

        public static void test_26_newReferenceArray_uninitialized() {
            Asserts.assertFalse(TestC1ArrayCreation.UninitializedValueClassInitialized);
            UninitializedValueClass[] array = (UninitializedValueClass[])ValueClass.newReferenceArray(UninitializedValueClass.class, ARRAY_SIZE);
            checkArray(array, false, true, true);
            Asserts.assertFalse(TestC1ArrayCreation.UninitializedValueClassInitialized);
        }

        public static void test_27_newNullableAtomicArray_noinline() {
            try {
                ByteValue[] array = (ByteValue[])ValueClass.newNullableAtomicArray(nullClass, ARRAY_SIZE);
            } catch(NullPointerException e) {
                return; // expected
            }
            Asserts.fail("No NPE thrown");
        }

        public static void test_28_newReferenceArray_noinline() {
            try {
                ByteValue[] array = (ByteValue[])ValueClass.newReferenceArray(nullClass, ARRAY_SIZE);
            } catch(NullPointerException e) {
                return; // expected
            }
            Asserts.fail("No NPE thrown");
        }
    }
}
