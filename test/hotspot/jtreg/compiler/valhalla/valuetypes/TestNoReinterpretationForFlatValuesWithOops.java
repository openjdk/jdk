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
 * @bug 8399322
 * @summary C2 must not reinterpret accesses to flat fields and arrays with embedded oops to preserve GC barriers
 * @requires vm.debug & vm.compiler2.enabled & vm.bits == 64 & vm.gc.G1 & vm.opt.final.UseCompressedOops == true
 * @enablePreview
 * @modules java.base/jdk.internal.value
 * @library /test/lib /
 * @run driver ${test.main.class} -XX:+UseG1GC
 */

package compiler.valhalla.valuetypes;

import compiler.lib.ir_framework.CompilePhase;
import compiler.lib.ir_framework.IR;
import compiler.lib.ir_framework.IRNode;
import compiler.lib.ir_framework.Run;
import compiler.lib.ir_framework.Test;
import compiler.lib.ir_framework.TestFramework;
import jdk.internal.value.ValueClass;
import jdk.test.lib.Asserts;

public class TestNoReinterpretationForFlatValuesWithOops {
    // A narrow oop, a short and the null marker fit in one 64-bit atomic store.
    static value class Value {
        final Object ref;
        final short number;

        Value(Object ref, short number) {
            this.ref = ref;
            this.number = number;
        }
    }

    static class Holder {
        Value value;
    }

    public static void main(String[] args) {
        new TestFramework().addFlags(args)
                .addFlags("--enable-preview",
                          "--add-exports=java.base/jdk.internal.value=ALL-UNNAMED",
                          "-XX:+UseCompressedOops", "-XX:+UnlockDiagnosticVMOptions",
                          "-XX:+UseFieldFlattening", "-XX:+UseArrayFlattening", "-XX:FlatArrayElementMaxOops=1",
                          "-XX:+UseNullableAtomicValueFlattening", "-XX:+UseG1GC")
                .start();
    }

    @Test
    @IR(phase = CompilePhase.BEFORE_MATCHING,
        applyIf = {"UseFieldFlattening", "true"},
        counts = {"StoreLWithNarrowOops", "> 0"},
        failOn = {IRNode.STORE_D})
    static void storeField(Holder holder, Object ref, short number) {
        holder.value = new Value(ref, number);
    }

    @Run(test = "storeField")
    static void checkStore() {
        Holder holder = new Holder();
        Asserts.assertNull(holder.value);
        Object ref = new Object();
        storeField(holder, ref, Short.MIN_VALUE);
        Value value = holder.value;
        Asserts.assertSame(value.ref, ref);
        Asserts.assertEquals(value.number, Short.MIN_VALUE);

        storeField(holder, null, (short) 0);
        value = holder.value;
        Asserts.assertNotNull(value);
        Asserts.assertNull(value.ref);
        Asserts.assertEquals(value.number, (short) 0);
    }

    @Test
    @IR(phase = CompilePhase.BEFORE_MATCHING,
        applyIf = {"UseArrayFlattening", "true"},
        counts = {"StoreLWithNarrowOops", "> 0"},
        failOn = {IRNode.STORE_D})
    static void storeArray(Value[] array, int index, Object ref, short number) {
        array[index] = new Value(ref, number);
    }

    @Run(test = "storeArray")
    static void checkArray() {
        Value[] array = new Value[2];
        Asserts.assertNull(array[1]);

        Object ref = new Object();
        storeArray(array, 1, ref, Short.MAX_VALUE);
        Asserts.assertSame(array[1].ref, ref);
        Asserts.assertEquals(array[1].number, Short.MAX_VALUE);

        storeArray(array, 1, null, (short) 0);
        Value written = array[1];
        Asserts.assertNotNull(written);
        Asserts.assertNull(written.ref);
        Asserts.assertEquals(written.number, (short) 0);
    }
}
