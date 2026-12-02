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

// TODO 8390508: Remove vm.flagless again with a fix for 8390508

/*
 * @test id=default
 * @bug 8398696
 * @summary Test correctness of array clone intrinsic.
 * @library /test/lib /
 * @requires vm.flagless
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run main ${test.main.class}
 */

/*
 * @test id=Xcomp
 * @bug 8398696
 * @library /test/lib /
 * @requires vm.flagless
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run main/othervm -Xcomp -XX:CompileOnly=${test.main.class}::test*
 *                   ${test.main.class}
 */


/*
 * @test id=NoTraps
 * @bug 8398696
 * @library /test/lib /
 * @requires vm.flagless
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run main/othervm -Xbatch -XX:-TieredCompilation -XX:CompileOnly=${test.main.class}::test*
 *                   -XX:+UnlockExperimentalVMOptions -XX:PerMethodSpecTrapLimit=0 -XX:PerMethodTrapLimit=0
 *                   ${test.main.class}
 */

/*
 * @test id=NoReduceInitialCardMarks
 * @bug 8398696
 * @library /test/lib /
 * @requires vm.compiler2.enabled & vm.flagless
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run main/othervm -Xbatch -XX:-TieredCompilation -XX:CompileOnly=${test.main.class}::test* -XX:-ReduceInitialCardMarks
 *                   ${test.main.class}
 */

/*
 * @test id=8398696-only-without-8390508
 * @bug 8398696
 * @summary Special flag combination that triggers 8398696 without also triggering 8390508.
 *          TODO 8390508: Remove this run again with the fix for 8390508.
 * @library /test/lib /
 * @requires vm.gc.Z & vm.flagless
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run main/othervm -Xbatch -XX:-TieredCompilation -XX:CompileOnly=${test.main.class}::test* -XX:+UseZGC
 *                   ${test.main.class} ZGC
 */

/*
 * @test id=AlwaysIncrementalInline
 * @bug 8398696
 * @library /test/lib /
 * @requires vm.flagless
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run main/othervm -Xbatch -XX:-TieredCompilation -XX:CompileOnly=${test.main.class}::test*
 *                   -XX:+IgnoreUnrecognizedVMOptions -XX:+AlwaysIncrementalInline
 *                   ${test.main.class}
 */

/*
 * @test id=NoArrayFlattening
 * @bug 8398696
 * @library /test/lib /
 * @requires vm.flagless
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run main/othervm -Xbatch -XX:+UnlockDiagnosticVMOptions -XX:CompileOnly=${test.main.class}::test*
 *                   -XX:-UseArrayFlattening
 *                   ${test.main.class}
 */

package compiler.valhalla.valuetypes;

import jdk.internal.value.ValueClass;
import jdk.internal.vm.annotation.LooselyConsistentValue;
import jdk.test.lib.Asserts;
import jdk.test.lib.Utils;

import java.util.Random;
import java.util.function.IntFunction;

public class TestArrayClone {
    static final Random RAND = Utils.getRandomInstance();
    static final int LEN = RAND.nextInt(10) + 1;
    static final int INIT = 444;

    static final Object[] OBJECT = new Object[LEN];

    static final String[] STRING = new String[LEN];
    static final Integer[] INTEGER = new Integer[LEN];

    static final VTwoShorts[] REFERENCE = (VTwoShorts[]) ValueClass.newReferenceArray(VTwoShorts.class, LEN);
    static final VTwoShorts2[] REFERENCE2 = (VTwoShorts2[]) ValueClass.newReferenceArray(VTwoShorts2.class, LEN);
    static final VTwoShorts[] NULLABLE = (VTwoShorts[]) ValueClass.newNullableAtomicArray(VTwoShorts.class, LEN);
    static final VTwoShorts2[] NULLABLE2 = (VTwoShorts2[]) ValueClass.newNullableAtomicArray(VTwoShorts2.class, LEN);
    static final VTwoShorts[] NULL_FREE_ATOMIC = (VTwoShorts[]) ValueClass.newNullRestrictedAtomicArray(VTwoShorts.class, LEN, new VTwoShorts(0));
    static final VTwoShorts2[] NULL_FREE_ATOMIC2 = (VTwoShorts2[]) ValueClass.newNullRestrictedAtomicArray(VTwoShorts2.class, LEN, new VTwoShorts2(0));
    static final VTwoShorts[] NULL_FREE_NON_ATOMIC = (VTwoShorts[]) ValueClass.newNullRestrictedNonAtomicArray(VTwoShorts.class, LEN, new VTwoShorts(0));
    static final VTwoShorts2[] NULL_FREE_NON_ATOMIC2 = (VTwoShorts2[]) ValueClass.newNullRestrictedNonAtomicArray(VTwoShorts2.class, LEN, new VTwoShorts2(0));

    static final VOop1[] OOP_1 = (VOop1[]) ValueClass.newNullRestrictedNonAtomicArray(VOop1.class, LEN, new VOop1(new Object()));
    static final VOop2[] OOP_2 = (VOop2[]) ValueClass.newNullRestrictedNonAtomicArray(VOop2.class, LEN, new VOop2(new Object()));

    private static <V> void init(V[] arr, IntFunction<V> constructor, int initValue) {
        for (int i = 0; i < arr.length; i++) {
            arr[i] = constructor.apply(initValue + i);
        }
    }

    static {
        init(REFERENCE, VTwoShorts::new, INIT);
        init(REFERENCE2, VTwoShorts2::new, INIT);
        init(NULLABLE, VTwoShorts::new, INIT);
        init(NULLABLE2, VTwoShorts2::new, INIT);
        init(NULL_FREE_ATOMIC, VTwoShorts::new, INIT);
        init(NULL_FREE_ATOMIC2, VTwoShorts2::new, INIT);
        init(NULL_FREE_NON_ATOMIC, VTwoShorts::new, INIT);
        init(NULL_FREE_NON_ATOMIC2, VTwoShorts2::new, INIT);

        for (int i = 0; i < LEN; i++) {
            OOP_1[i] = new VOop1(new VTwoShorts(INIT + i));
            OOP_2[i] = new VOop2(new VTwoShorts(INIT + i));
            INTEGER[i] = INIT + i;
            STRING[i] = String.valueOf(INIT + i);
            OBJECT[i] = new Object();
        }
    }

    public static void main(String[] args) {
        final boolean runAllTests = args.length > 0 && args[0].equals("ZGC");
        for (int i = 0; i < 20_000; i++) {
            boolean flag = i % 2 == 0;
            verifyClone(testIntegerArray(), INTEGER);
            verifyClone(testStringArray(), STRING);
            verifyClone(testObjectArray(), OBJECT);
            verifyClone(testRefArray(), REFERENCE);
            verifyClone(testWithOop(), OOP_1);
            verifyClone(testNullableAtomic(), NULLABLE);
            verifyClone(testNullFreeAtomic(), NULL_FREE_ATOMIC);
            verifyClone(testNullFreeNonAtomic(), NULL_FREE_NON_ATOMIC);
            verifyClone(testMixedRefArrays(flag), flag ? REFERENCE : REFERENCE2);
            verifyClone(testMixedKnownLayout1(flag), flag ? REFERENCE : NULLABLE);
            verifyClone(testMixedKnownLayout2(flag), flag ? REFERENCE : NULL_FREE_ATOMIC);
            verifyClone(testMixedKnownLayout3(flag), flag ? REFERENCE : NULL_FREE_NON_ATOMIC);
            if (runAllTests) {
                verifyClone(testMixedNullableAtomicArrays(flag), flag ? NULLABLE : NULLABLE2);
                verifyClone(testMixedNullFreeAtomicArrays(flag), flag ? NULL_FREE_ATOMIC : NULL_FREE_ATOMIC2);
                verifyClone(testMixedNullFreeNonAtomicArrays(flag), flag ? NULL_FREE_NON_ATOMIC : NULL_FREE_NON_ATOMIC2);
                verifyClone(testMixedWithOops(flag), flag ? OOP_1 : OOP_2);
            }

            // TODO 8390508: Will trigger 8390508 - enable again with fix for 8390508.
//            verifyClone(testMixedKnownLayout4(flag), flag ? NULLABLE : NULL_FREE_ATOMIC);
//            verifyClone(testMixedKnownLayout5(flag), flag ? NULLABLE : NULL_FREE_NON_ATOMIC);
//            verifyClone(testMixedKnownLayout6(flag), flag ? NULL_FREE_ATOMIC : NULL_FREE_NON_ATOMIC);
            verifyClone(testMixedKnownUnknownLayoutRef(flag, REFERENCE), REFERENCE);
            verifyClone(testMixedKnownUnknownLayoutRef(flag, NULLABLE), flag ? REFERENCE : NULLABLE);
            verifyClone(testMixedKnownUnknownLayoutRef(flag, NULL_FREE_ATOMIC), flag ? REFERENCE : NULL_FREE_ATOMIC);
            verifyClone(testMixedKnownUnknownLayoutRef(flag, NULL_FREE_NON_ATOMIC), flag ? REFERENCE : NULL_FREE_NON_ATOMIC);
            verifyClone(testMixedKnownUnknownLayoutRef(flag, STRING), flag ? REFERENCE : STRING);
            verifyClone(testMixedKnownUnknownLayoutRef(flag, INTEGER), flag ? REFERENCE : INTEGER);
            verifyClone(testMixedKnownUnknownLayoutRef(flag, OBJECT), flag ? REFERENCE : OBJECT);
            verifyClone(testMixedKnownUnknownLayoutNullable(flag, REFERENCE), flag ? NULLABLE : REFERENCE);
            verifyClone(testMixedKnownUnknownLayoutNullable(flag, NULLABLE), NULLABLE);
            verifyClone(testMixedKnownUnknownLayoutNullable(flag, NULL_FREE_ATOMIC), flag ? NULLABLE : NULL_FREE_ATOMIC);
            verifyClone(testMixedKnownUnknownLayoutNullable(flag, NULL_FREE_NON_ATOMIC), flag ? NULLABLE : NULL_FREE_NON_ATOMIC);
            verifyClone(testMixedKnownUnknownLayoutNullable(flag, STRING), flag ? NULLABLE : STRING);
            verifyClone(testMixedKnownUnknownLayoutNullable(flag, INTEGER), flag ? NULLABLE : INTEGER);
            verifyClone(testMixedKnownUnknownLayoutNullable(flag, OBJECT), flag ? NULLABLE : OBJECT);
            verifyClone(testMixedKnownUnknownLayoutNullFreeAtomic(flag, REFERENCE), flag ? NULL_FREE_ATOMIC : REFERENCE);
            verifyClone(testMixedKnownUnknownLayoutNullFreeAtomic(flag, NULLABLE), flag ? NULL_FREE_ATOMIC : NULLABLE);
            verifyClone(testMixedKnownUnknownLayoutNullFreeAtomic(flag, NULL_FREE_ATOMIC), NULL_FREE_ATOMIC);
            verifyClone(testMixedKnownUnknownLayoutNullFreeAtomic(flag, NULL_FREE_NON_ATOMIC), flag ? NULL_FREE_ATOMIC : NULL_FREE_NON_ATOMIC);
            verifyClone(testMixedKnownUnknownLayoutNullFreeAtomic(flag, STRING), flag ? NULL_FREE_ATOMIC : STRING);
            verifyClone(testMixedKnownUnknownLayoutNullFreeAtomic(flag, INTEGER), flag ? NULL_FREE_ATOMIC : INTEGER);
            verifyClone(testMixedKnownUnknownLayoutNullFreeAtomic(flag, OBJECT), flag ? NULL_FREE_ATOMIC : OBJECT);
            verifyClone(testMixedKnownUnknownLayoutNullFreeNonAtomic(flag, REFERENCE), flag ? NULL_FREE_NON_ATOMIC : REFERENCE);
            verifyClone(testMixedKnownUnknownLayoutNullFreeNonAtomic(flag, NULLABLE), flag ? NULL_FREE_NON_ATOMIC : NULLABLE);
            verifyClone(testMixedKnownUnknownLayoutNullFreeNonAtomic(flag, NULL_FREE_ATOMIC), flag ? NULL_FREE_NON_ATOMIC : NULL_FREE_ATOMIC);
            verifyClone(testMixedKnownUnknownLayoutNullFreeNonAtomic(flag, NULL_FREE_NON_ATOMIC), NULL_FREE_NON_ATOMIC);
            verifyClone(testMixedKnownUnknownLayoutNullFreeNonAtomic(flag, STRING), flag ? NULL_FREE_NON_ATOMIC : STRING);
            verifyClone(testMixedKnownUnknownLayoutNullFreeNonAtomic(flag, INTEGER), flag ? NULL_FREE_NON_ATOMIC : INTEGER);
            verifyClone(testMixedKnownUnknownLayoutNullFreeNonAtomic(flag, OBJECT), flag ? NULL_FREE_NON_ATOMIC : OBJECT);
            verifyClone(testUnknownLayout(REFERENCE), REFERENCE);
            verifyClone(testUnknownLayout(NULLABLE), NULLABLE);
            verifyClone(testUnknownLayout(NULL_FREE_ATOMIC), NULL_FREE_ATOMIC);
            verifyClone(testUnknownLayout(NULL_FREE_NON_ATOMIC), NULL_FREE_NON_ATOMIC);
            verifyClone(testUnknownLayout(STRING), STRING);
            verifyClone(testUnknownLayout(INTEGER), INTEGER);
            verifyClone(testUnknownLayout(OBJECT), OBJECT);
            verifyClone(testMixedClassesAndLayout1(flag), flag ? REFERENCE : NULLABLE2);
            verifyClone(testMixedClassesAndLayout2(flag), flag ? REFERENCE : NULL_FREE_ATOMIC2);
            verifyClone(testMixedClassesAndLayout3(flag), flag ? REFERENCE : NULL_FREE_NON_ATOMIC2);
            // TODO 8390508: Will trigger 8390508 - enable again with fix for 8390508.
//            verifyClone(testMixedClassesAndLayout4(flag), flag ? NULLABLE : NULL_FREE_ATOMIC2);
//            verifyClone(testMixedClassesAndLayout5(flag), flag ? NULLABLE : NULL_FREE_NON_ATOMIC2);
//            verifyClone(testMixedClassesAndLayout6(flag), flag ? NULL_FREE_ATOMIC : NULL_FREE_NON_ATOMIC2);
        }
    }

    static Integer[] testIntegerArray() {
        return INTEGER.clone();
    }

    static String[] testStringArray() {
        return STRING.clone();
    }

    static Object[] testObjectArray() {
        return OBJECT.clone();
    }

    static VTwoShorts[] testRefArray() {
        return REFERENCE.clone();
    }

    static VOop1[] testWithOop() {
        return OOP_1.clone();
    }

    static VTwoShorts[] testNullableAtomic() {
        return NULLABLE.clone();
    }

    static VTwoShorts[] testNullFreeAtomic() {
        return NULL_FREE_ATOMIC.clone();
    }

    static VTwoShorts[] testNullFreeNonAtomic() {
        return NULL_FREE_NON_ATOMIC.clone();
    }

    static VBaseTwoShorts[] testMixedRefArrays(boolean flag) {
        VBaseTwoShorts[] arr = flag ? REFERENCE : REFERENCE2;
        return arr.clone();
    }

    static VBaseTwoShorts[] testMixedNullableAtomicArrays(boolean flag) {
        VBaseTwoShorts[] arr = flag ? NULLABLE : NULLABLE2;
        return arr.clone();
    }

    static VBaseTwoShorts[] testMixedNullFreeAtomicArrays(boolean flag) {
        VBaseTwoShorts[] arr = flag ? NULL_FREE_ATOMIC : NULL_FREE_ATOMIC2;
        return arr.clone();
    }

    static VBaseTwoShorts[] testMixedNullFreeNonAtomicArrays(boolean flag) {
        VBaseTwoShorts[] arr = flag ? NULL_FREE_NON_ATOMIC : NULL_FREE_NON_ATOMIC2;
        return arr.clone();
    }

    static VOopBase[] testMixedWithOops(boolean flag) {
        VOopBase[] arr = flag ? OOP_1 : OOP_2;
        return arr.clone();
    }

    static VTwoShorts[] testMixedKnownLayout1(boolean flag) {
        VTwoShorts[] arr = flag ? REFERENCE : NULLABLE;
        return arr.clone();
    }

    static VTwoShorts[] testMixedKnownLayout2(boolean flag) {
        VTwoShorts[] arr = flag ? REFERENCE : NULL_FREE_ATOMIC;
        return arr.clone();
    }

    static VTwoShorts[] testMixedKnownLayout3(boolean flag) {
        VTwoShorts[] arr = flag ? REFERENCE : NULL_FREE_NON_ATOMIC;
        return arr.clone();
    }

    static VTwoShorts[] testMixedKnownLayout4(boolean flag) {
        VTwoShorts[] arr = flag ? NULLABLE : NULL_FREE_ATOMIC;
        return arr.clone();
    }

    static VTwoShorts[] testMixedKnownLayout5(boolean flag) {
        VTwoShorts[] arr = flag ? NULLABLE : NULL_FREE_NON_ATOMIC;
        return arr.clone();
    }

    static VTwoShorts[] testMixedKnownLayout6(boolean flag) {
        VTwoShorts[] arr = flag ? NULL_FREE_ATOMIC : NULL_FREE_NON_ATOMIC;
        return arr.clone();
    }

    static Object[] testMixedKnownUnknownLayoutRef(boolean flag, Object[] unknownArr) {
        Object[] arr = flag ? REFERENCE : unknownArr;
        return arr.clone();
    }

    static Object[] testMixedKnownUnknownLayoutNullable(boolean flag, Object[] unknownArr) {
        Object[] arr = flag ? NULLABLE : unknownArr;
        return arr.clone();
    }

    static Object[] testMixedKnownUnknownLayoutNullFreeAtomic(boolean flag, Object[] unknownArr) {
        Object[] arr = flag ? NULL_FREE_ATOMIC : unknownArr;
        return arr.clone();
    }

    static Object[] testMixedKnownUnknownLayoutNullFreeNonAtomic(boolean flag, Object[] unknownArr) {
        Object[] arr = flag ? NULL_FREE_NON_ATOMIC : unknownArr;
        return arr.clone();
    }

    static Object[] testUnknownLayout(Object[] unknownArr) {
        return unknownArr.clone();
    }

    static Object[] testMixedClassesAndLayout1(boolean flag) {
        Object[] arr = flag ? REFERENCE : NULLABLE2;
        return arr.clone();
    }

    static Object[] testMixedClassesAndLayout2(boolean flag) {
        Object[] arr = flag ? REFERENCE : NULL_FREE_ATOMIC2;
        return arr.clone();
    }

    static Object[] testMixedClassesAndLayout3(boolean flag) {
        Object[] arr = flag ? REFERENCE : NULL_FREE_NON_ATOMIC2;
        return arr.clone();
    }

    static Object[] testMixedClassesAndLayout4(boolean flag) {
        Object[] arr = flag ? NULLABLE : NULL_FREE_ATOMIC2;
        return arr.clone();
    }

    static Object[] testMixedClassesAndLayout5(boolean flag) {
        Object[] arr = flag ? NULLABLE : NULL_FREE_NON_ATOMIC2;
        return arr.clone();
    }

    static Object[] testMixedClassesAndLayout6(boolean flag) {
        Object[] arr = flag ? NULL_FREE_ATOMIC : NULL_FREE_NON_ATOMIC2;
        return arr.clone();
    }

    static void verifyClone(Object[] cloned, Object[] expected) {
        Asserts.assertTrue(cloned != expected, "different arrays");
        Asserts.assertEQ(cloned.length, expected.length, "same sizes");
        Asserts.assertEQ(cloned.getClass(), expected.getClass(), "same classes");
        Asserts.assertEQ(ValueClass.isFlatArray(cloned), ValueClass.isFlatArray(expected), "same flatness");
        Asserts.assertEQ(ValueClass.isNullRestrictedArray(cloned), ValueClass.isNullRestrictedArray(expected), "same nullness");
        Asserts.assertEQ(ValueClass.isAtomicArray(cloned), ValueClass.isAtomicArray(expected), "same atomicity");

        for (int i = 0; i < cloned.length; i++) {
            Asserts.assertTrue(cloned[i] == expected[i], "must be equal");
        }
    }

    @LooselyConsistentValue
    static abstract value class VBaseTwoShorts {}

    @LooselyConsistentValue
    static value class VTwoShorts extends VBaseTwoShorts {
        short x;
        short y;

        VTwoShorts(int i) {
            x = (short) i;
            y = (short) (i + 1);
        }

        @Override
        public String toString() {
            return "x=" + x + ", y=" + y;
        }
    }

    @LooselyConsistentValue
    static value class VTwoShorts2 extends VBaseTwoShorts {
        short x;
        short y;

        VTwoShorts2(int i) {
            x = (short) i;
            y = (short) (i + 1);
        }

        @Override
        public String toString() {
            return "x=" + x + ", y=" + y;
        }
    }

    @LooselyConsistentValue
    static abstract value class VOopBase {
        Object oBase;

        VOopBase(Object o) {
            this.oBase = o;
        }
    }

    @LooselyConsistentValue
    static value class VOop1 extends VOopBase {
        Object o;

        VOop1(Object o) {
            this.o = o;
            super(o);
        }
    }

    @LooselyConsistentValue
    static value class VOop2 extends VOopBase {
        Object o;

        VOop2(Object o) {
            this.o = o;
            super(o);
        }
    }
}
