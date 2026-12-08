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
 *
 */

package compiler.loopopts;

import compiler.lib.ir_framework.*;
import jdk.internal.foreign.CABI;
import jtreg.SkippedException;

import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.Linker;
import java.lang.foreign.SymbolLookup;
import java.lang.foreign.ValueLayout;
import java.lang.invoke.MethodHandle;

/*
 * @test
 * @bug 8399305
 * @summary A downcall to a critical function polls for no safepoint, so a loop around
 *          one must keep a safepoint of its own.
 * @requires vm.compiler2.enabled
 * @modules java.base/jdk.internal.foreign
 * @library /test/lib /
 * @run driver ${test.main.class}
 */
public class TestCriticalDowncallLoopSafepoint {
    public static void main(String[] args) {
        // The fallback linker calls native code through a native method, not linkToNative.
        if (CABI.current() == CABI.FALLBACK || CABI.current() == CABI.UNSUPPORTED) {
            throw new SkippedException("no downcall stubs: " + CABI.current());
        }
        TestFramework.runWithFlags("--enable-native-access=ALL-UNNAMED");
    }

    // Loaded only in the test VM, which has the native library on its path.
    static class Native {
        static {
            System.loadLibrary("CriticalDowncallLoopSafepoint");
        }

        static final MethodHandle IDENTITY = Linker.nativeLinker().downcallHandle(
                SymbolLookup.loaderLookup().findOrThrow("identity"),
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT),
                Linker.Option.critical(false));
    }

    @ForceInline
    static int identity(int x) {
        try {
            return (int) Native.IDENTITY.invokeExact(x);
        } catch (Throwable t) {
            throw new RuntimeException(t);
        }
    }

    static int limit = 10_000;
    static int stride = 1;
    static double doubleLimit = 10_000;
    static long lFld;

    // A non-counted loop: the loop's own safepoint must not be removed by
    // IdealLoopTree::check_safepts because of the call.
    @Test
    @IR(counts = {IRNode.STATIC_CALL_OF_METHOD, "linkToNative.*", ">= 1",
                  IRNode.SAFEPOINT, ">= 1"})
    public static int testNonCountedLoop() {
        int sum = 0;
        for (int i = 0; i < limit; i += stride) {
            sum += identity(i);
        }
        return sum;
    }

    // The loop's safepoint directly follows the call once Double.longBitsToDouble
    // (a MoveL2D) is folded after loop opts: it must not be removed by
    // SafePointNode::Ideal because of the call.
    @Test
    @IR(counts = {IRNode.STATIC_CALL_OF_METHOD, "linkToNative.*", ">= 1",
                  IRNode.SAFEPOINT, ">= 1"})
    public static double testSafepointAfterCall() {
        int r = 0;
        double d = 0;
        for (double i = 0; i < doubleLimit; i++) {
            r = identity(r);
            d = Double.longBitsToDouble(lFld);
        }
        return d + r;
    }

    // A counted loop (the call writes memory, so the limit is a constant): a loop
    // with a call is neither strip mined nor given a safepoint, so the call must
    // not count as one.
    @Test
    @IR(counts = {IRNode.STATIC_CALL_OF_METHOD, "linkToNative.*", ">= 1",
                  IRNode.COUNTED_LOOP, ">= 1"})
    @IR(applyIf = {"UseCountedLoopSafepoints", "true"},
        counts = {IRNode.SAFEPOINT, ">= 1"})
    public static int testCountedLoop() {
        int sum = 0;
        for (int i = 0; i < 10_000; i++) {
            sum += identity(i);
        }
        return sum;
    }
}
