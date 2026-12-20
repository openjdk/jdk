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
 * @bug 8398834
 * @summary [AArch64] Acquire ordering is lost when an atomic-add result is unused
 *
 * On AArch64 with LSE, a volatile atomic add/exchange
 * (VarHandle.getAndAdd/getAndSet) is lowered to an acq_rel LSE RMW
 * (LDADDAL/SWPAL). When the result is discarded, the old value is dead and
 * the destination register can be zr, degrading the instruction to the
 * no-result form (e.g. STADDAL) that drops the acquire side. This test
 * exercises these volatile RMWs with unused results and checks that the
 * acquire ordering is still honored. The acquire-mode variants
 * (getAndAddAcquire/getAndSetAcquire) are deliberately not used: C2 lowers
 * them to a ldar/casl sequence, which does not go through the affected LSE
 * RMW path.
 *
 * The check: once the guard store is observed by a plain pre-read, the
 * subsequent volatile RMW reads-from that store and must therefore order
 * the plain data read after the preceding data write.
 *
 * This test is best-effort: the forbidden reordering may not always manifest
 * on a given machine. The jcstress tests in the openjdk/jcstress repository
 * provide a stronger check.
 *
 * @requires os.arch == "aarch64"
 * @requires vm.compiler2.enabled
 * @run main/othervm/timeout=300 -XX:+UseLSE Test8398834
 */

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;

public class Test8398834 {

    static final VarHandle VH_A;
    static int newVal;
    static {
        try {
            VH_A = MethodHandles.lookup().findVarHandle(Test8398834.class, "a", int.class);
        } catch (NoSuchFieldException | IllegalAccessException e) {
            throw new IllegalStateException(e);
        }
    }

    int x;   // plain data variable
    int a;   // guard variable

    /**
     * Writer: write the data, then publish it with a release store.
     */
    void writer() {
        x = 1;
        VH_A.setRelease(this, 1);
    }

    /**
     * Reader for the atomic add path. Returns true on a violation.
     */
    boolean readerAdd() {
        int pre = a;                        // plain pre-read of the guard
        VH_A.getAndAdd(this, newVal);       // Volatile atomic add (acquire on read); result discarded.
        return pre == 1 && x == 0;          // stale data despite observed guard
    }

    /**
     * Reader for the atomic exchange path. Returns true on a violation.
     */
    boolean readerXchg() {
        int pre = a;                        // plain pre-read of the guard
        VH_A.getAndSet(this, 2);            // Volatile atomic exchange (acquire on read); result discarded.
        return pre == 1 && x == 0;          // stale data despite observed guard
    }

    public static void main(String[] args) throws Exception {
        final int ITERATIONS = 100_000;
        newVal = 2;
        for (int i = 0; i < ITERATIONS; i++) {
            Test8398834 state = new Test8398834();
            state.x = 0;
            state.a = 0;

            final boolean useAdd = (i % 2) == 0;
            Violation v = new Violation();

            Thread writer = new Thread(state::writer);
            Thread reader = new Thread(() -> {
                v.failed = useAdd ? state.readerAdd() : state.readerXchg();
            });
            writer.start();
            reader.start();
            writer.join();
            reader.join();

            if (v.failed) {
                throw new RuntimeException("Acquire ordering lost with unused atomic " +
                        (useAdd ? "add" : "exchange") + " result at iteration " + i);
            }
        }
        System.out.println("Test8398834: ok");
    }

    static class Violation {
        volatile boolean failed;
    }
}
