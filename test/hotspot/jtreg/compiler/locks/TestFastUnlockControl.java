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
 * @bug 8399261
 * @summary FastUnlock must remain after the release barrier
 * @requires vm.compiler2.enabled
 * @library /test/lib /
 * @modules java.base/jdk.internal.vm.annotation
 * @run driver ${test.main.class}
 */

package compiler.locks;

import compiler.lib.ir_framework.*;

import java.util.concurrent.CountDownLatch;
import jdk.internal.vm.annotation.Contended;
import jdk.test.lib.process.ProcessTools;
import jdk.test.lib.process.OutputAnalyzer;

public class TestFastUnlockControl {
    private static int counter;

    // Ensure that fast unlock node can't cross the memory barrier.
    @Test
    @IR(applyIfPlatformOr = {"x64", "true", "aarch64", "true"},
        phase = CompilePhase.PRINT_OPTO_ASSEMBLY,
            counts = { IRNode.OPTO_FAST_UNLOCK,         "1",
                       IRNode.OPTO_MEMBAR_RELEASE_LOCK, "1"},
            failOn = { IRNode.OPTO_FAST_UNLOCK_BEFORE_MEMBAR_RELEASE_LOCK })
    public static synchronized int test(int value) {
        int previous = counter;
        counter = value;
        return previous;
    }

    @Run(test = "test", mode = RunMode.STANDALONE)
    public static void run() {
        counter = 0;
        int previous = 0;
        for (int i = 0; i < 30_000; i++) {
            int actual = test(i);
            if (actual != previous) {
                throw new AssertionError("Unexpected value: " + actual + ", expected: " + previous);
            }
            previous = i;
        }
    }

    // Keep the protected data on a different cache line from the monitor's
    // object header, so updating the lock does not also bring the data into
    // the reader's cache. This makes early unlocking observable at runtime.
    @Contended
    static class ConcurrentTest {
        int first;
        int second;
        volatile boolean stop;
        volatile int cnt;

        int testRead() {
            int a;
            int b;
            synchronized (this) {
                a = first;
                b = second;
            }
            // Check outside the synchronized block. An inlined comparison
            // would kill flags and could prevent the unlock from moving.
            return check(a, b);
        }

        static int check(int a, int b) {
            if (a != b) {
                throw new AssertionError("Inconsistent protected fields: " + a + ", " + b);
            }
            return a + b;
        }

        synchronized void testWrite(int value) {
            first = value;
            Thread.yield();
            second = value;
            // This call kills flags and keeps the writer's unlock after
            // both stores, isolating the early unlock in the reader.
            Thread.yield();
        }

        static void coordinate(CountDownLatch latch) {
            latch.countDown();

            while (true) {
                try {
                    latch.await();
                    return;
                } catch (InterruptedException e) {
                    // ignore intermittent interruptions
                    if (Thread.currentThread().isInterrupted()) {
                        throw new InternalError("interrupted");
                    }
                }
            }
        }

        public static void main(String[] args) throws Exception {
            ConcurrentTest state = new ConcurrentTest();
            for (int i = 0; i < 20_000; i++) {
                state.testWrite(0); // compile
                check(state.testRead(), 0);
            }

            final CountDownLatch barrier0 = new CountDownLatch(2);

            final Throwable[] failure = new Throwable[1];
            Thread writer = new Thread(() -> {
                try {
                    coordinate(barrier0);
                    while (!state.stop) {
                        state.testWrite(1);
                        state.testWrite(0);
                        state.cnt++;
                    }
                } catch (Throwable t) {
                    failure[0] = t;
                }
            });

            state.testRead();

            writer.start();

            try {
                coordinate(barrier0);

                do {
                    for (int i = 0; i < 200_000; i++) {
                        state.testRead();
                    }
                } while (state.cnt < 100_000 && writer.isAlive());
            } finally {
                state.stop = true;
                writer.join();
            }
            if (failure[0] != null) {
                throw new AssertionError("Writer failed", failure[0]);
            }
            System.out.println("TEST PASSED");
        }
    }

    public static void main(String[] args) throws Exception {
        String target = ConcurrentTest.class.getName();
        OutputAnalyzer output = ProcessTools.executeTestJava(
                "--add-exports=java.base/jdk.internal.vm.annotation=ALL-UNNAMED",
                "-Xbatch", "-XX:-TieredCompilation", "-XX:+OptoScheduling", "-XX:-RestrictContended",
                "-XX:CompileCommand=compileonly," + target + "::test*",
                "-XX:CompileCommand=dontinline," + target + "::check",
                ConcurrentTest.class.getName());
        output.shouldHaveExitValue(0);

        TestFramework.runWithFlags("-Xbatch", "-XX:-TieredCompilation", "-XX:+OptoScheduling");
    }
}