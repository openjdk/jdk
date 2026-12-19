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

import compiler.lib.ir_framework.*;
import jdk.internal.value.ValueClass;
import jdk.internal.vm.annotation.LooselyConsistentValue;
import jdk.test.lib.Asserts;
import jdk.test.lib.Utils;

import java.util.Random;
import java.util.function.BiFunction;

import static compiler.lib.ir_framework.Compiler.C2;
import static compiler.lib.ir_framework.IRNode.*;

/*
 * @test
 * @bug 8400064
 * @key randomness
 * @summary Test array stores including value class arrays.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class} 0
 */

/*
 * @test
 * @bug 8400064
 * @key randomness
 * @summary Test array stores including value class arrays.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class} 1
 */

/*
 * @test
 * @bug 8400064
 * @key randomness
 * @summary Test array stores including value class arrays.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class} 2
 */

/*
 * @test
 * @bug 8400064
 * @key randomness
 * @summary Test array stores including value class arrays.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class} 3
 */

/*
 * @test
 * @bug 8400064
 * @key randomness
 * @summary Test array stores including value class arrays.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class} 4
 */

/*
 * @test
 * @bug 8400064
 * @key randomness
 * @summary Test array stores including value class arrays.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class} 5
 */

/*
 * @test
 * @bug 8400064
 * @key randomness
 * @summary Test array stores including value class arrays.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class} 6
 */

/*
 * @test
 * @bug 8400064
 * @key randomness
 * @summary Test array stores including value class arrays.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class} non-null-speculation
 */

/*
 * @test
 * @bug 8400064
 * @key randomness
 * @summary Test array stores including value class arrays.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 *          java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class} nullable-fallback
 */

@ForceCompileClassInitializer
public class TestArrayStore {
    static final Random RAND = Utils.getRandomInstance();
    static final int LEN = 3;
    static final int INIT = 444;

    static final V1[] REFERENCE_V1 = (V1[]) ValueClass.newReferenceArray(V1.class, LEN);
    static final V1[] NULLABLE_V1 = (V1[]) ValueClass.newNullableAtomicArray(V1.class, LEN);
    static final V1[] NULL_FREE_ATOMIC_V1 = (V1[]) ValueClass.newNullRestrictedAtomicArray(V1.class, LEN, new V1(0));
    static final V1[] NULL_FREE_NON_ATOMIC_V1 = (V1[]) ValueClass.newNullRestrictedNonAtomicArray(V1.class, LEN, new V1(0));

    static final V2[] REFERENCE_V2 = (V2[]) ValueClass.newReferenceArray(V2.class, LEN);
    static final V2[] NULLABLE_V2 = (V2[]) ValueClass.newNullableAtomicArray(V2.class, LEN);
    static final V2[] NULL_FREE_ATOMIC_V2 = (V2[]) ValueClass.newNullRestrictedAtomicArray(V2.class, LEN, new V2(0));
    static final V2[] NULL_FREE_NON_ATOMIC_V2 = (V2[]) ValueClass.newNullRestrictedNonAtomicArray(V2.class, LEN, new V2(0));

    static final NotFlattenable[] REFERENCE_NOT_FLATTENABLE = (NotFlattenable[]) ValueClass.newReferenceArray(NotFlattenable.class, LEN);
    static final NotFlattenable[] NULLABLE_NOT_FLATTENABLE = (NotFlattenable[]) ValueClass.newNullableAtomicArray(NotFlattenable.class, LEN);
    static final NotFlattenable[] NULL_FREE_NOT_FLATTENABLE = (NotFlattenable[]) ValueClass.newNullRestrictedNonAtomicArray(NotFlattenable.class, LEN, new NotFlattenable(INIT));
    static final String ARRAY_NULL_CHECK = "null_check' action='maybe_recompile'";
    static final String GEN_CHECKCAST_NULL_CHECK = "null_check' action='make_not_entrant'";

    static Object oFld;
    static int zero = 0;
    static NotFlattenable notFlattenable1 = new NotFlattenable(RAND.nextInt());
    static NotFlattenable notFlattenable2 = new NotFlattenable(notFlattenable1.i + INIT);
    static NotFlattenable notFlattenable3 = new NotFlattenable(notFlattenable2.i + INIT);
    static Identity identity1 = new Identity(RAND.nextInt());
    static Identity identity2 = new Identity(notFlattenable1.i + INIT);
    static Identity identity3 = new Identity(notFlattenable2.i + INIT);
    static V1 v11 = new V1(RAND.nextInt());
    static V1 v12 = new V1(v11.i + INIT);
    static V1 v13 = new V1(v12.i + INIT);
    static V2 v21 = new V2(RAND.nextInt());
    static V2 v22 = new V2(v21.i + INIT);
    static V2 v23 = new V2(v22.i + INIT);

    static {
        for (int i = 0; i < LEN; i++) {
            REFERENCE_NOT_FLATTENABLE[i] = new NotFlattenable(i + INIT);
            NULLABLE_NOT_FLATTENABLE[i] = new NotFlattenable(i + INIT);
            NULL_FREE_NOT_FLATTENABLE[i] = new NotFlattenable(i + INIT);
            REFERENCE_V1[i] = new V1(i + INIT);
            NULLABLE_V1[i] = new V1(i + INIT);
            NULL_FREE_ATOMIC_V1[i] = new V1(i + INIT);
            NULL_FREE_NON_ATOMIC_V1[i] = new V1(i + INIT);
            REFERENCE_V2[i] = new V2(i + INIT);
            NULLABLE_V2[i] = new V2(i + INIT);
            NULL_FREE_ATOMIC_V2[i] = new V2(i + INIT);
            NULL_FREE_NON_ATOMIC_V2[i] = new V2(i + INIT);
        }
    }

    public static void main(String[] args) {
        Scenario[] scenarios = ValueTypes.DEFAULT_SCENARIOS;
        scenarios[2].addFlags("--enable-preview", "-XX:+IgnoreUnrecognizedVMOptions", "-XX:-MonomorphicArrayCheck", "-XX:-UncommonNullCast", "-XX:+StressArrayCopyMacroNode");
        scenarios[3].addFlags("--enable-preview", "-XX:+UnlockDiagnosticVMOptions", "-XX:+UseArrayFlattening", "-XX:+IgnoreUnrecognizedVMOptions", "-XX:-MonomorphicArrayCheck", "-XX:-UncommonNullCast");
        scenarios[4].addFlags("--enable-preview", "-XX:+IgnoreUnrecognizedVMOptions", "-XX:-MonomorphicArrayCheck", "-XX:-UncommonNullCast");
        scenarios[5].addFlags("--enable-preview", "-XX:+IgnoreUnrecognizedVMOptions", "-XX:-MonomorphicArrayCheck", "-XX:-UncommonNullCast", "-XX:+StressArrayCopyMacroNode");

        // Only do IR matching for two controlled scenarios below since speculation can make it hard to match on null
        // checks which would require a more careful case distinction while not gaining much.
        for (Scenario scenario : scenarios) {
            scenario.addFlags("-DVerifyIR=false");
        }
        Scenario scenario;
        if (args[0].equals("non-null-speculation")) {
            scenario = createScenarioForIRMatching(7).addFlags("-XX:+UncommonNullCast");
        } else if (args[0].equals("nullable-fallback")) {
            scenario = createScenarioForIRMatching(8).addFlags("-XX:-UncommonNullCast");
        } else {
            scenario = scenarios[Integer.parseInt(args[0])];
        }
        ValueTypes.getFramework()
                  .addFlags(scenario.getFlags().toArray(new String[0])) // No need for scenarios with 1 scenario per run
                  .start();
    }

    static Scenario createScenarioForIRMatching(int index) {
        Scenario scenario = new Scenario(index,
                                         "-XX:+IgnoreUnrecognizedVMOptions",
                                         "-XX:+UseArrayFlattening",
                                         "-XX:-UseArrayLoadStoreProfile",
                                         "-XX:-MonomorphicArrayCheck");
        ValueTypes.prependValhallaFlags(scenario);
        return scenario;
    }

    @DontCompile(C2)
    private static <ArrayType, InitType extends ArrayType, StoredElement>
    void run(ArrayType[] arr, InitType init0, InitType init1, StoredElement obj,
             BiFunction<ArrayType[], StoredElement, Object> test) {
        arr[0] = init0;
        arr[1] = init1;
        Object result = test.apply(arr, obj);
        Asserts.assertEQ(obj, result);
        Asserts.assertEQ(arr[0], result);
        Asserts.assertNE(arr[0], init0);
        Asserts.assertEQ(arr[1], init1);
        Asserts.assertEQ(arr[1], oFld);
    }

    @DontCompile(C2)
    private static <ArrayType, InitType extends ArrayType, StoredElement>
    void runWithNullPointerException(ArrayType[] arr, InitType init0, InitType init1,
                                     BiFunction<ArrayType[], StoredElement, Object> test) {
        arr[0] = init0;
        arr[1] = init1;
        try {
            test.apply(arr, null);
            Asserts.fail("Should throw NullPointerException");
        } catch (NullPointerException e) {
            // Expected
        }
        Asserts.assertEQ(arr[0], init0);
        Asserts.assertEQ(arr[1], init1);
    }

    @DontCompile(C2)
    private static <ArrayType, InitType extends ArrayType, StoredElement>
    void runWithArrayStoreException(ArrayType[] arr, InitType init0, InitType init1, StoredElement obj,
                                    BiFunction<ArrayType[], StoredElement, Object> test) {
        arr[0] = init0;
        arr[1] = init1;
        try {
            test.apply(arr, obj);
            Asserts.fail("Should throw ArrayStoreException");
        } catch (ArrayStoreException e) {
            // Expected
        }
        Asserts.assertEQ(arr[0], init0);
        Asserts.assertEQ(arr[1], init1);
    }

    @Test
    @IR(applyIf = {"UncommonNullCast", "true"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, "1"}, // speculative non-null check for object to store
        failOn = {LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    @IR(applyIf = {"UncommonNullCast", "false"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  // Without UncommonNullCast: No non-null speculation for object to store. Instead, emit a full
                  // null check together with a null-free check to deoptimize if we store null into a null-free array.
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testNotFlattenableObject(Object[] array, NotFlattenable obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different trap actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testNotFlattenableObjectNull(Object[] array, NotFlattenable obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testNotFlattenableObjectMixedNull(Object[] array, NotFlattenable obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    @Run(test = {"testNotFlattenableObject"})
    static void runNotFlattenableObject(RunInfo info) {
        runNotFlattenableObject(TestArrayStore::testNotFlattenableObject);
        if (!info.isWarmUp()) {
            runNotFlattenableObjectNull(TestArrayStore::testNotFlattenableObject);
        }
    }

    @Run(test = {"testNotFlattenableObjectNull"})
    static void runNotFlattenableObjectNull(RunInfo info) {
        runNotFlattenableObjectNull(TestArrayStore::testNotFlattenableObjectNull);
        if (!info.isWarmUp()) {
            runNotFlattenableObject(TestArrayStore::testNotFlattenableObjectNull);
        }
    }

    @Run(test = {"testNotFlattenableObjectMixedNull"})
    static void runNotFlattenableObjectMixedNull() {
        runNotFlattenableObject(TestArrayStore::testNotFlattenableObjectMixedNull);
        runNotFlattenableObjectNull(TestArrayStore::testNotFlattenableObjectMixedNull);
    }

    @DontCompile(C2)
    private static void runNotFlattenableObject(BiFunction<Object[], NotFlattenable, Object> test) {
        run(new Object[LEN], notFlattenable1, notFlattenable2, notFlattenable3, test);
        run(REFERENCE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, notFlattenable3, test);
        run(NULLABLE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, notFlattenable3, test);
        run(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, notFlattenable3, test);
        runWithArrayStoreException(REFERENCE_V1, v11, v12, notFlattenable1, test);
        runWithArrayStoreException(NULLABLE_V1, v11, v12, notFlattenable1, test);
        runWithArrayStoreException(NULL_FREE_ATOMIC_V1, v11, v12, notFlattenable1, test);
        runWithArrayStoreException(NULL_FREE_NON_ATOMIC_V1, v11, v12, notFlattenable1, test);
    }

    @DontCompile(C2)
    private static void runNotFlattenableObjectNull(BiFunction<Object[], NotFlattenable, Object> test) {
        run(new Object[LEN], notFlattenable1, notFlattenable2, null, test);
        run(REFERENCE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, null, test);
        run(NULLABLE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, null, test);
        runWithNullPointerException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, test);
        run(REFERENCE_V1, v11, v12, null, test);
        run(NULLABLE_V1, v11, v12, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V1, v11, v12, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V1, v11, v12, test);
    }

    @Test
    @IR(applyIf = {"UncommonNullCast", "true"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, "1"}, // speculative non-null check for object to store
        failOn = {LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    @IR(applyIf = {"UncommonNullCast", "false"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  // Without UncommonNullCast: No non-null speculation for object to store. Instead, emit a full
                  // null check together with a null-free check to deoptimize if we store null into a null-free array.
                  INLINE_ARRAY_NULL_GUARD, "1",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testIdentityObject(Object[] array, Identity obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testIdentityObjectNull(Object[] array, Identity obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testIdentityObjectMixedNull(Object[] array, Identity obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    @Run(test = {"testIdentityObject"})
    static void runIdentityObject(RunInfo info) {
        runIdentityObject(TestArrayStore::testIdentityObject);
        if (!info.isWarmUp()) {
            runIdentityObjectNull(TestArrayStore::testIdentityObject);
        }
    }

    @Run(test = {"testIdentityObjectNull"})
    static void runIdentityObjectNull(RunInfo info) {
        runIdentityObjectNull(TestArrayStore::testIdentityObjectNull);
        if (!info.isWarmUp()) {
            runIdentityObject(TestArrayStore::testIdentityObjectNull);
        }
    }

    @Run(test = {"testIdentityObjectMixedNull"})
    static void runWithIdentityMixedNull() {
        runIdentityObject(TestArrayStore::testIdentityObjectMixedNull);
        runIdentityObjectNull(TestArrayStore::testIdentityObjectMixedNull);
    }

    @DontCompile(C2)
    private static void runIdentityObject(BiFunction<Object[], Identity, Object> test) {
        run(new Object[LEN], identity1, identity2, identity3, test);
        run(new Identity[LEN], identity1, identity2, identity3, test);
        runWithArrayStoreException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, identity1, test);
        runWithArrayStoreException(REFERENCE_V1, v11, v12, identity1, test);
        runWithArrayStoreException(NULLABLE_V1, v11, v12, identity1, test);
        runWithArrayStoreException(NULL_FREE_ATOMIC_V1, v11, v12, identity1, test);
        runWithArrayStoreException(NULL_FREE_NON_ATOMIC_V1, v11, v12, identity1, test);
    }

    @DontCompile(C2)
    private static void runIdentityObjectNull(BiFunction<Object[], Identity, Object> test) {
        run(new Object[LEN], identity1, identity2, null, test);
        run(new Identity[LEN], identity1, identity2, null, test);
        runWithNullPointerException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, test);
        run(REFERENCE_V1, v11, v12, null, test);
        run(NULLABLE_V1, v11, v12, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V1, v11, v12, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V1, v11, v12, test);
    }

    @Test
    @IR(applyIf = {"UncommonNullCast", "true"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, "1", // speculative non-null check for object to store
                  // Storing object with abstract type -> don't know exact layout.
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"})
    @IR(applyIf = {"UncommonNullCast", "false"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  // Without UncommonNullCast: No non-null speculation for object to store. Instead, emit a full
                  // null check together with a null-free check to deoptimize if we store null into a null-free array.
                  INLINE_ARRAY_NULL_GUARD, "1",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"})
    static Object testAbstractObject(Object[] array, VBase obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testAbstractObjectNull(Object[] array, VBase obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testAbstractObjectMixedNull(Object[] array, VBase obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    @Run(test = {"testAbstractObject"})
    static void runAbstractObject(RunInfo info) {
        runAbstractObject(TestArrayStore::testAbstractObject);
        if (!info.isWarmUp()) {
            runAbstractObjectNull(TestArrayStore::testAbstractObject);
        }
    }

    @Run(test = {"testAbstractObjectNull"})
    static void runAbstractObjectNull(RunInfo info) {
        runAbstractObjectNull(TestArrayStore::testAbstractObjectNull);
        if (!info.isWarmUp()) {
            runAbstractObject(TestArrayStore::testAbstractObjectNull);
        }
    }

    @Run(test = {"testAbstractObjectMixedNull"})
    static void runAbstractObjectMixedNull() {
        runAbstractObject(TestArrayStore::testAbstractObjectMixedNull);
        runAbstractObjectNull(TestArrayStore::testAbstractObjectMixedNull);
    }

    @DontCompile(C2)
    private static void runAbstractObject(BiFunction<Object[], VBase, Object> test) {
        run(new Object[LEN], v11, v21, v12, test);
        run(new VBase[LEN], v11, v21, v12, test);
        run(REFERENCE_V1, v11, v12, v13, test);
        run(NULLABLE_V1, v11, v12, v13, test);
        run(NULL_FREE_ATOMIC_V1, v11, v12, v13, test);
        run(NULL_FREE_NON_ATOMIC_V1, v11, v12, v13, test);
        run(REFERENCE_V2, v21, v22, v23, test);
        run(NULLABLE_V2, v21, v22, v23, test);
        run(NULL_FREE_ATOMIC_V2, v21, v22, v23, test);
        run(NULL_FREE_NON_ATOMIC_V2, v21, v22, v23, test);
        runWithArrayStoreException(REFERENCE_V1, v11, v12, v21, test);
        runWithArrayStoreException(NULLABLE_V1, v11, v12, v22, test);
        runWithArrayStoreException(NULL_FREE_ATOMIC_V1, v11, v12, v23, test);
        runWithArrayStoreException(NULL_FREE_NON_ATOMIC_V1, v11, v12, v23, test);
        runWithArrayStoreException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, v12, test);
    }

    @DontCompile(C2)
    private static void runAbstractObjectNull(BiFunction<Object[], VBase, Object> test) {
        run(new Object[LEN], v11, v21, null, test);
        run(new VBase[LEN], v11, v21, null, test);
        runWithNullPointerException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, test);
        run(REFERENCE_V1, v11, v12, null, test);
        run(NULLABLE_V1, v11, v12, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V1, v11, v12, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V1, v11, v12, test);
        run(REFERENCE_V2, v21, v22, null, test);
        run(NULLABLE_V2, v21, v22, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V2, v21, v22, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V2, v21, v22, test);
    }

    @Test
    @IR(applyIf = {"UncommonNullCast", "true"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, "1", // speculative non-null check for object to store
                  // Storing object with type Object -> don't know exact layout.
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"})
    @IR(applyIf = {"UncommonNullCast", "false"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  // Without UncommonNullCast: No non-null speculation for object to store. Instead, emit a full
                  // null check together with a null-free check to deoptimize if we store null into a null-free array.
                  INLINE_ARRAY_NULL_GUARD, "1",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"})
    static Object testObjectObject(Object[] array, Object obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testObjectObjectNull(Object[] array, Object obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testObjectObjectMixedNull(Object[] array, Object obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    @Run(test = {"testObjectObject"})
    static void runObjectObject(RunInfo info) {
        runObjectObject(TestArrayStore::testObjectObject);
        if (!info.isWarmUp()) {
            runObjectObjectNull(TestArrayStore::testObjectObject);
        }
    }

    @Run(test = {"testObjectObjectNull"})
    static void runObjectObjectNull(RunInfo info) {
        runObjectObjectNull(TestArrayStore::testObjectObjectNull);
        if (!info.isWarmUp()) {
            runObjectObject(TestArrayStore::testObjectObjectNull);
        }
    }

    @Run(test = {"testObjectObjectMixedNull"})
    static void runObjectObjectMixedNull() {
        runObjectObject(TestArrayStore::testObjectObjectMixedNull);
        runObjectObjectNull(TestArrayStore::testObjectObjectMixedNull);
    }

    @DontCompile(C2)
    private static void runObjectObject(BiFunction<Object[], Object, Object> test) {
        run(new Object[LEN], v11, v21, v12, test);
        run(new Object[LEN], new Object(), new Object(), new Object(), test);
        run(new Identity[LEN], identity1, identity2, identity3, test);
        run(new VBase[LEN], v11, v21, v12, test);
        run(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, notFlattenable3, test);
        run(REFERENCE_V1, v11, v12, v13, test);
        run(NULLABLE_V1, v11, v12, v13, test);
        run(NULL_FREE_ATOMIC_V1, v11, v12, v13, test);
        run(NULL_FREE_NON_ATOMIC_V1, v11, v12, v13, test);
        run(REFERENCE_V2, v21, v22, v23, test);
        run(NULLABLE_V2, v21, v22, v23, test);
        run(NULL_FREE_ATOMIC_V2, v21, v22, v23, test);
        run(NULL_FREE_NON_ATOMIC_V2, v21, v22, v23, test);
        runWithArrayStoreException(REFERENCE_V1, v11, v12, v21, test);
        runWithArrayStoreException(NULLABLE_V1, v11, v12, v22, test);
        runWithArrayStoreException(NULL_FREE_ATOMIC_V1, v11, v12, v23, test);
        runWithArrayStoreException(NULL_FREE_NON_ATOMIC_V1, v11, v12, v23, test);
        runWithArrayStoreException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, v12, test);
    }

    @DontCompile(C2)
    private static void runObjectObjectNull(BiFunction<Object[], Object, Object> test) {
        run(new Object[LEN], v11, v21, null, test);
        run(new Object[LEN], new Object(), new Object(), null, test);
        run(new Identity[LEN], identity1, identity2, null, test);
        run(new VBase[LEN], v11, v21, null, test);
        runWithNullPointerException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, test);
        run(REFERENCE_V1, v11, v12, null, test);
        run(NULLABLE_V1, v11, v12, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V1, v11, v12, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V1, v11, v12, test);
        run(REFERENCE_V2, v21, v22, null, test);
        run(NULLABLE_V2, v21, v22, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V2, v21, v22, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V2, v21, v22, test);
    }

    @Test
    @IR(applyIf = {"UncommonNullCast", "true"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, "1", // speculative non-null check for object to store
                  // Storing object with abstract type -> don't know exact layout.
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"})
    @IR(applyIf = {"UncommonNullCast", "false"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  // Without UncommonNullCast: No non-null speculation for object to store. Instead, emit a full
                  // null check together with a null-free check to deoptimize if we store null into a null-free array.
                  INLINE_ARRAY_NULL_GUARD, "1",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"})
    static Object testAbstractToAbstract(VBase[] array, VBase obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testAbstractToAbstractNull(VBase[] array, VBase obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testAbstractToAbstractMixedNull(VBase[] array, VBase obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    @Run(test = {"testAbstractToAbstract"})
    static void runAbstractToAbstract(RunInfo info) {
        runAbstractToAbstract(TestArrayStore::testAbstractToAbstract);
        if (!info.isWarmUp()) {
            runAbstractToAbstractNull(TestArrayStore::testAbstractToAbstract);
        }
    }

    @Run(test = {"testAbstractToAbstractNull"})
    static void runAbstractToAbstractNull(RunInfo info) {
        runAbstractToAbstractNull(TestArrayStore::testAbstractToAbstractNull);
        if (!info.isWarmUp()) {
            runAbstractToAbstract(TestArrayStore::testAbstractToAbstractNull);
        }
    }

    @Run(test = {"testAbstractToAbstractMixedNull"})
    static void runAbstractToAbstractMixedNull() {
        runAbstractToAbstract(TestArrayStore::testAbstractToAbstractMixedNull);
        runAbstractToAbstractNull(TestArrayStore::testAbstractToAbstractMixedNull);
    }

    @DontCompile(C2)
    private static void runAbstractToAbstract(BiFunction<VBase[], VBase, Object> test) {
        run(new VBase[LEN], v11, v21, v12, test);
        run(REFERENCE_V1, v11, v12, v13, test);
        run(NULLABLE_V1, v11, v12, v13, test);
        run(NULL_FREE_ATOMIC_V1, v11, v12, v13, test);
        run(NULL_FREE_NON_ATOMIC_V1, v11, v12, v13, test);
        run(REFERENCE_V2, v21, v22, v23, test);
        run(NULLABLE_V2, v21, v22, v23, test);
        run(NULL_FREE_ATOMIC_V2, v21, v22, v23, test);
        run(NULL_FREE_NON_ATOMIC_V2, v21, v22, v23, test);
        runWithArrayStoreException(REFERENCE_V1, v11, v12, v21, test);
        runWithArrayStoreException(NULLABLE_V1, v11, v12, v22, test);
        runWithArrayStoreException(NULL_FREE_ATOMIC_V1, v11, v12, v23, test);
        runWithArrayStoreException(NULL_FREE_NON_ATOMIC_V1, v11, v12, v23, test);
    }

    @DontCompile(C2)
    private static void runAbstractToAbstractNull(BiFunction<VBase[], VBase, Object> test) {
        run(new VBase[LEN], v11, v21, null, test);
        run(REFERENCE_V1, v11, v12, null, test);
        run(NULLABLE_V1, v11, v12, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V1, v11, v12, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V1, v11, v12, test);
        run(REFERENCE_V2, v21, v22, null, test);
        run(NULLABLE_V2, v21, v22, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V2, v21, v22, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V2, v21, v22, test);
    }

    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    static Object testV1ToV1(V1[] array, V1 obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    static Object testV1ToV1Null(V1[] array, V1 obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    static Object testV1ToV1MixedNull(V1[] array, V1 obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    @Run(test = {"testV1ToV1"})
    static void runV1ToV1(RunInfo info) {
        runV1ToV1(TestArrayStore::testV1ToV1);
        if (!info.isWarmUp()) {
            runV1ToV1Null(TestArrayStore::testV1ToV1);
        }
    }

    @Run(test = {"testV1ToV1Null"})
    static void runV1ToV1Null(RunInfo info) {
        runV1ToV1Null(TestArrayStore::testV1ToV1Null);
        if (!info.isWarmUp()) {
            runV1ToV1(TestArrayStore::testV1ToV1Null);
        }
    }

    @Run(test = {"testV1ToV1MixedNull"})
    static void runV1ToV1MixedNull() {
        runV1ToV1(TestArrayStore::testV1ToV1MixedNull);
        runV1ToV1Null(TestArrayStore::testV1ToV1MixedNull);
    }

    @DontCompile(C2)
    private static void runV1ToV1(BiFunction<V1[], V1, Object> test) {
        run(REFERENCE_V1, v11, v12, v13, test);
        run(NULLABLE_V1, v11, v12, v13, test);
        run(NULL_FREE_ATOMIC_V1, v11, v12, v13, test);
        run(NULL_FREE_NON_ATOMIC_V1, v11, v12, v13, test);
    }

    @DontCompile(C2)
    private static void runV1ToV1Null(BiFunction<V1[], V1, Object> test) {
        run(REFERENCE_V1, v11, v12, null, test);
        run(NULLABLE_V1, v11, v12, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V1, v11, v12, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V1, v11, v12, test);
    }

    @Test
    @IR(applyIf = {"UncommonNullCast", "true"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, "1", // speculative non-null check for object to store
                  LOAD_UNKNOWN_VALUE, "2"}, // Don't know the layout for the loads
        failOn = {STORE_UNKNOWN_VALUE}) // V1 could be flat, but we speculated obj to be non-null
    @IR(applyIf = {"UncommonNullCast", "false"},
        counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1",
                  // Without UncommonNullCast: No non-null speculation for object to store. Instead, emit a full
                  // null check together with a null-free check to deoptimize if we store null into a null-free array.
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"}, // V1 could be flat, but we could not speculate that obj is non-null
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testV1ToObject(Object[] array, V1 obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testV1ToObjectNull(Object[] array, V1 obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  LOAD_UNKNOWN_VALUE, "2",
                  STORE_UNKNOWN_VALUE, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK})
    static Object testV1ToObjectMixedNull(Object[] array, V1 obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    @Run(test = {"testV1ToObject"})
    static void runV1ToObject(RunInfo info) {
        runV1ToObject(TestArrayStore::testV1ToObject);
        if (!info.isWarmUp()) {
            runV1ToObjectNull(TestArrayStore::testV1ToObject);
        }
    }

    @Run(test = {"testV1ToObjectNull"})
    static void runV1ToObjectNull(RunInfo info) {
        runV1ToObjectNull(TestArrayStore::testV1ToObjectNull);
        if (!info.isWarmUp()) {
            runV1ToObject(TestArrayStore::testV1ToObjectNull);
        }
    }

    @Run(test = {"testV1ToObjectMixedNull"})
    static void runV1ToObjectMixedNull() {
        runV1ToObject(TestArrayStore::testV1ToObjectMixedNull);
        runV1ToObjectNull(TestArrayStore::testV1ToObjectMixedNull);
    }

    @DontCompile(C2)
    private static void runV1ToObject(BiFunction<Object[], V1, Object> test) {
        run(new Object[LEN], v11, v21, v12, test);
        run(new VBase[LEN], v11, v21, v12, test);
        run(REFERENCE_V1, v11, v12, v13, test);
        run(NULLABLE_V1, v11, v12, v13, test);
        run(NULL_FREE_ATOMIC_V1, v11, v12, v13, test);
        run(NULL_FREE_NON_ATOMIC_V1, v11, v12, v13, test);
        runWithArrayStoreException(REFERENCE_V2, v21, v22, v11, test);
        runWithArrayStoreException(NULLABLE_V2, v21, v22, v11, test);
        runWithArrayStoreException(NULL_FREE_ATOMIC_V2, v21, v22, v11, test);
        runWithArrayStoreException(NULL_FREE_NON_ATOMIC_V2, v21, v22, v11, test);
        runWithArrayStoreException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, v11, test);
    }

    @DontCompile(C2)
    private static void runV1ToObjectNull(BiFunction<Object[], V1, Object> test) {
        run(new Object[LEN], v11, v21, null, test);
        run(new VBase[LEN], v11, v21, null, test);
        run(REFERENCE_V1, v11, v12, null, test);
        run(NULLABLE_V1, v11, v12, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V1, v11, v12, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V1, v11, v12, test);
        run(REFERENCE_V2, v21, v22, null, test);
        run(NULLABLE_V2, v21, v22, null, test);
        runWithNullPointerException(NULL_FREE_ATOMIC_V2, v21, v22, test);
        runWithNullPointerException(NULL_FREE_NON_ATOMIC_V2, v21, v22, test);
        runWithNullPointerException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, test);
    }

    @Test
    @IR(counts = {NULL_CHECK_TRAP, "1", // No null-free arrays requiring a null check
                  TRAP_WITH, ARRAY_NULL_CHECK, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    static Object testIdentityToIdentity(Identity[] array, Identity obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "1"}, // No null-free arrays requiring a null check
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    static Object testIdentityToIdentityNull(Identity[] array, Identity obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "1"}, // No null-free arrays requiring a null check
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    static Object testIdentityToIdentityMixedNull(Identity[] array, Identity obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    @Run(test = {"testIdentityToIdentity"})
    static void runIdentityToIdentity(RunInfo info) {
        runIdentityToIdentity(TestArrayStore::testIdentityToIdentity);
        if (!info.isWarmUp()) {
            runIdentityToIdentityNull(TestArrayStore::testIdentityToIdentity);
        }
    }

    @Run(test = {"testIdentityToIdentityNull"})
    static void runIdentityToIdentityNull(RunInfo info) {
        runIdentityToIdentityNull(TestArrayStore::testIdentityToIdentityNull);
        if (!info.isWarmUp()) {
            runIdentityToIdentity(TestArrayStore::testIdentityToIdentityNull);
        }
    }

    @Run(test = {"testIdentityToIdentityMixedNull"})
    static void runIdentityToIdentityMixedNull() {
        runIdentityToIdentity(TestArrayStore::testIdentityToIdentityMixedNull);
        runIdentityToIdentityNull(TestArrayStore::testIdentityToIdentityMixedNull);
    }

    @DontCompile(C2)
    private static void runIdentityToIdentity(BiFunction<Identity[], Identity, Object> test) {
        run(new Identity[LEN], identity1, identity2, identity3, test);
    }

    @DontCompile(C2)
    private static void runIdentityToIdentityNull(BiFunction<Identity[], Identity, Object> test) {
        run(new Identity[LEN], identity1, identity2, null, test);
    }

    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2",
                  TRAP_WITH, ARRAY_NULL_CHECK, "1"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    static Object testNotFlattenable(NotFlattenable[] array, NotFlattenable obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    static Object testNotFlattenableNull(NotFlattenable[] array, NotFlattenable obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    // Observed null -> cannot speculate on non-null.
    // Due to trap profiling, we might end up with different actions and thus only check with NULL_CHECK_TRAP.
    @Test
    @IR(counts = {NULL_CHECK_TRAP, "2"},
        failOn = {TRAP_WITH, GEN_CHECKCAST_NULL_CHECK, LOAD_UNKNOWN_VALUE, STORE_UNKNOWN_VALUE})
    static Object testNotFlattenableMixedNull(NotFlattenable[] array, NotFlattenable obj) {
        array[0] = obj;
        oFld = array[1];
        return array[zero];
    }

    @Run(test = {"testNotFlattenable"})
    static void runNotFlattenable(RunInfo info) {
        runNotFlattenable(TestArrayStore::testNotFlattenable);
        if (!info.isWarmUp()) {
            runNotFlattenableNull(TestArrayStore::testNotFlattenable);
        }
    }

    @Run(test = {"testNotFlattenableNull"})
    static void runNotFlattenableNull(RunInfo info) {
        runNotFlattenableNull(TestArrayStore::testNotFlattenableNull);
        if (!info.isWarmUp()) {
            runNotFlattenable(TestArrayStore::testNotFlattenableNull);
        }
    }

    @Run(test = {"testNotFlattenableMixedNull"})
    static void runNotFlattenableMixedNull() {
        runNotFlattenable(TestArrayStore::testNotFlattenableMixedNull);
        runNotFlattenableNull(TestArrayStore::testNotFlattenableMixedNull);
    }

    @DontCompile(C2)
    private static void runNotFlattenable(BiFunction<NotFlattenable[], NotFlattenable, Object> test) {
        run(REFERENCE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, notFlattenable3, test);
        run(NULLABLE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, notFlattenable3, test);
        run(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, notFlattenable3, test);
    }

    @DontCompile(C2)
    private static void runNotFlattenableNull(BiFunction<NotFlattenable[], NotFlattenable, Object> test) {
        run(REFERENCE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, null, test);
        run(NULLABLE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, null, test);
        runWithNullPointerException(NULL_FREE_NOT_FLATTENABLE, notFlattenable1, notFlattenable2, test);
    }

    @LooselyConsistentValue
    static value class NotFlattenable {
        private Object o1 = null;
        private Object o2 = null;
        private Object o3 = null;
        private Object o4 = null;
        private Object o5 = null;
        private Object o6 = null;
        int i;

        NotFlattenable(int i) {
            this.i = i;
        }
    }

    static class Identity {
        int i;

        Identity(int i) {
            this.i = i;
        }
    }

    static abstract value class VBase {}

    @LooselyConsistentValue
    static value class V1 extends VBase {
        int i;

        V1(int i) {
            this.i = i;
        }
    }

    @LooselyConsistentValue
    static value class V2 extends VBase {
        int i;

        V2(int i) {
            this.i = i;
        }
    }
}
