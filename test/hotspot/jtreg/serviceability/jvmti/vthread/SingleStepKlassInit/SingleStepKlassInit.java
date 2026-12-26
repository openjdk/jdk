/*
 * Copyright (c) 2025, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @test id=default
 * @library /test/lib
 * @modules java.base/java.lang:+open jdk.management
 * @requires vm.continuations
 * @run main/othervm/native -agentlib:SingleStepKlassInit -XX:CompileCommand=exclude,SingleStepKlassInit::lambda$main*
 *      -XX:CompileCommand=exclude,SingleStepKlassInit$$Lambda*::run SingleStepKlassInit
 */

import java.util.concurrent.Semaphore;

import jdk.test.lib.thread.VThreadRunner;

public class SingleStepKlassInit {
    private static final int MAX_VTHREAD_COUNT = 8 * Runtime.getRuntime().availableProcessors();

    private static native void setSingleSteppingMode(boolean enable);
    private static native boolean didSingleStep();

    public static void main(String args[]) throws Exception {
        class InitSignals {
            static final Semaphore started = new Semaphore(0);
            static final Semaphore done = new Semaphore(0);
            static void awaitStarted() {
                started.acquireUninterruptibly();
            }
            static void signalStarted() {
                started.release();
            }
            static void awaitDone() {
                done.acquireUninterruptibly();
            }
            static void signalDone() {
                done.release();
            }
        }

        class TestClass {
            static {
                InitSignals.signalStarted();
                InitSignals.awaitDone();
            }
            static void m() {
            }
        }

        // Need at least two carriers due to pinning when executing class initializer.
        VThreadRunner.ensureParallelism(2);

        setSingleSteppingMode(true);
        Thread[] vthreads = new Thread[MAX_VTHREAD_COUNT];
        for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
            var started = new Semaphore(0);
            vthreads[i] = Thread.ofVirtual().start(() -> {
                started.release();
                TestClass.m();
            });
            started.acquire();
            if (i == 0) {
                InitSignals.awaitStarted();
            } else {
                VThreadRunner.awaitClassInitWait(vthreads[i]);
            }
        }

        InitSignals.signalDone();
        for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
            vthreads[i].join();
        }
        setSingleSteppingMode(false);

        if (!didSingleStep()) {
            throw new RuntimeException("No SingleStep events");
        }
    }
}
