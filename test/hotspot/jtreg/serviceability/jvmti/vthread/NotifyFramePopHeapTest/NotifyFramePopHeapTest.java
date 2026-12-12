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
 * @test id=default
 * @bug 8398481
 * @summary Verifies JVMTI NotifyFramePop on compiled heap frames
 * @requires vm.jvmti & vm.continuations
 * @library /test/lib
 * @run main/othervm/native -agentlib:NotifyFramePopHeapTest -XX:CompileCommand=dontinline,*::foo NotifyFramePopHeapTest
 */

/*
 * @test id=zgc
 * @bug 8398481
 * @summary Verifies JVMTI NotifyFramePop on compiled heap frames
 * @requires vm.jvmti & vm.continuations
 * @requires vm.gc.Z
 * @library /test/lib
 * @run main/othervm/native -agentlib:NotifyFramePopHeapTest -XX:CompileCommand=dontinline,*::foo -XX:+UseZGC NotifyFramePopHeapTest
 */

import static jdk.test.lib.Asserts.assertTrue;

import java.time.Instant;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.locks.LockSupport;

public class NotifyFramePopHeapTest {
    static final int MAX_VTHREAD_COUNT = 5096;
    static final int ITERATIONS = 3;
    static final int MAX_DEPTH = 64;
    static volatile boolean done;

    static native void notifyFramePop(Thread thread);

    static void foo(int depth) {
        if (depth > 0) {
            foo(depth - 1);
            return;
        }
        while (!done) {
          LockSupport.park();
        }
    }

    static void triggerGC() {
        while (!done) {
          System.gc();
          try {
            Thread.sleep(50);
          } catch (InterruptedException ie) {}
        }
    }

    public static void main(String[] args) throws Exception {
        for (int i = 0; i < ITERATIONS; i++) {
            done = false;
            test();
            System.out.println(Instant.now() + " => " + i + " of " + ITERATIONS);
        }
    }

    static public void test() throws Exception {
        Thread[] vthreads = new Thread[MAX_VTHREAD_COUNT];
        CountDownLatch[] started = new CountDownLatch[MAX_VTHREAD_COUNT];
        for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
            final int id = i;
            started[i] = new CountDownLatch(1);
            vthreads[i] = Thread.ofVirtual().start(() -> {
                started[id].countDown();
                foo(MAX_DEPTH);
            });
        }

        for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
            started[i].await();
            await(vthreads[i], Thread.State.WAITING);
        }

        Thread gcBasher = Thread.ofPlatform().start(() -> triggerGC());

        for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
            notifyFramePop(vthreads[i]);
        }

        done = true;
        for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
            LockSupport.unpark(vthreads[i]);
        }
        for (int i = 0; i < MAX_VTHREAD_COUNT; i++) {
            vthreads[i].join();
        }
        gcBasher.join();
    }

    /**
     * Waits for the given thread to reach a given state.
     */
    private static void await(Thread thread, Thread.State expectedState) throws InterruptedException {
        Thread.State state = thread.getState();
        while (state != expectedState) {
            assertTrue(state != Thread.State.TERMINATED, "Thread has terminated");
            Thread.sleep(1);
            state = thread.getState();
        }
    }
}
