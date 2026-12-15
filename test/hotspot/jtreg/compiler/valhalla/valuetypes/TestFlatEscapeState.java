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
import jdk.test.lib.Asserts;

/*
 * @test
 * @bug 8399617
 * @summary C2 must correctly handle flattened oop escape state and aliasing. C2
 *          must rerun escape analysis after flat access expansion.
 * @library /test/lib /
 * @enablePreview
 * @modules java.base/jdk.internal.value
 * @run driver ${test.main.class}
 */

public class TestFlatEscapeState {

    static class IdentityObject {
        int val;
    }

    static value class Value {
        IdentityObject io;
        int i;

        Value(IdentityObject io, int i) {
            this.io = io;
            this.i = i;
            super();
        }
    }

    static IdentityObject global;

    public static void main(String[] args) {
        TestFramework.runWithFlags("--enable-preview", "--add-exports",
                                   "java.base/jdk.internal.value=ALL-UNNAMED");
    }

    @Test
    // With a second iteration of escape analysis, after flat access expansion,
    // we can scalarize the allocations.
    @IR(failOn = {IRNode.ALLOC, IRNode.ALLOC_ARRAY})
    static int testFlatInitializedLoad() {
        IdentityObject io = new IdentityObject();
        io.val = 5;
        Value[] array = (Value[]) ValueClass.newNullRestrictedAtomicArray(Value.class, 2, new Value(io, 2));
        array[1].io.val = 7; // array[1].io is the same oop as io
        return io.val; // Must return 7
    }

    @Check(test = "testFlatInitializedLoad")
    void checkFlatInitializedLoad(int result) {
        Asserts.assertEQ(result, 7);
    }

    @Test
    static int testFlatInitializedLoadGlobalEscape() {
        // Allocation must always globally escape, in all escape analysis
        // iterations
        IdentityObject io = new IdentityObject();
        io.val = 5;
        Value[] array = (Value[]) ValueClass.newNullRestrictedAtomicArray(Value.class, 2, new Value(io, 2));
        IdentityObject loaded_io = array[1].io;
        global = loaded_io;
        loaded_io.val = 7;
        return io.val;
    }

    @Check(test = "testFlatInitializedLoadGlobalEscape")
    void checkFlatInitializedLoadGlobalEscape(int result) {
        Asserts.assertEQ(result, 7);
        Asserts.assertNotNull(global);
        Asserts.assertEQ(global.val, 7);
    }

    @Test
    static int testFlatInitializedClonedLoad() {
        IdentityObject io = new IdentityObject();
        io.val = 5;
        Value[] array = (Value[]) ValueClass.newNullRestrictedAtomicArray(Value.class, 2, new Value(io, 2));
        array.clone()[1].io.val = 7; // Stress with clone as well
        return io.val;
    }

    @Check(test = "testFlatInitializedClonedLoad")
    void checkFlatInitializedClonedLoad(int result) {
        Asserts.assertEQ(result, 7);
    }
}
