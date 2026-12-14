/*
 * Copyright (c) 2026, Datadog, Inc. All rights reserved.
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
 * @bug 8398467
 * @summary GetStackTrace with a negative start_depth on a virtual thread whose
 *          frames are in stack chunks
 * @requires vm.continuations
 * @library /test/lib
 * @modules java.base/java.lang:+open
 *          java.base/jdk.internal.vm:+open
 * @run main/othervm/native -Xss1m -XX:CompileCommand=dontinline,GetStackTraceNegativeDepthTest::recurse
 *                          -agentlib:GetStackTraceNegativeDepthTest GetStackTraceNegativeDepthTest
 */

import java.lang.reflect.Field;
import java.util.Arrays;
import java.util.concurrent.locks.LockSupport;

import jdk.internal.vm.Continuation;
import jdk.internal.vm.StackChunk;

/*
 * Negative start depths must select the same frames as slicing the full stack
 * trace from the bottom, including when the trace spans multiple stack chunks.
 */
public class GetStackTraceNegativeDepthTest {
    private static final int DEPTH = 256;
    private static final int EXTRA_DEPTH = 384;
    private static final int JVMTI_ERROR_ILLEGAL_ARGUMENT = 103;

    // A null thread means the current thread. Each frame is "<class>.<method>@<location>".
    // Returns null and sets lastError if GetStackTrace fails.
    static native String[] stackTrace(Thread thread, int startDepth, int maxCount);
    static native int lastError();

    static volatile int parkPhase;
    static volatile int resumePhase;

    static void recurse(int depth, Runnable atBottom) {
        if (depth > 0) {
            recurse(depth - 1, atBottom);
        } else {
            atBottom.run();
        }
    }

    static void park(int phase) {
        parkPhase = phase;
        while (resumePhase < phase) {
            LockSupport.park();
        }
    }

    static void awaitPark(Thread vthread, int phase, Throwable[] failure) throws InterruptedException {
        while (true) {
            int observedPhase = parkPhase;
            Thread.State state = vthread.getState();
            if (observedPhase == phase && state == Thread.State.WAITING) {
                return;
            }
            if (state == Thread.State.TERMINATED) {
                vthread.join();
                throw new RuntimeException("Virtual thread terminated before park " + phase, failure[0]);
            }
            Thread.sleep(10);
        }
    }

    static void resume(Thread vthread, int phase) {
        resumePhase = phase;
        LockSupport.unpark(vthread);
    }

    static void checkChunkCount(Thread vthread, int minChunks) {
        try {
            Field cont = vthread.getClass().getDeclaredField("cont");
            cont.setAccessible(true);
            Field tail = Continuation.class.getDeclaredField("tail");
            tail.setAccessible(true);
            int count = 0;
            for (StackChunk chunk = (StackChunk) tail.get(cont.get(vthread)); chunk != null; chunk = chunk.parent()) {
                if (!chunk.isEmpty()) {
                    count++;
                }
            }
            if (count < minChunks) {
                throw new RuntimeException("Expected at least " + minChunks + " non-empty stack chunks, got " + count);
            }
        } catch (ReflectiveOperationException e) {
            throw new RuntimeException(e);
        }
    }

    public static void main(String[] args) throws Exception {
        Throwable[] failure = new Throwable[1];
        Thread vthread = Thread.ofVirtual()
            .uncaughtExceptionHandler((thread, exception) -> failure[0] = exception)
            .start(() -> recurse(DEPTH, () -> {
                park(1);
                // Older frames are still frozen in the first chunk. Recurse
                // deeply enough that the second park must allocate a new chunk
                // while those older frames remain frozen.
                recurse(EXTRA_DEPTH, () -> {
                    park(2);
                    checkChunkCount(Thread.currentThread(), 1);
                    check("mounted virtual thread", null);
                });
            }));
        try {
            awaitPark(vthread, 1, failure);
            checkChunkCount(vthread, 1);
            check("unmounted virtual thread", vthread);
            resume(vthread, 1);

            awaitPark(vthread, 2, failure);
            checkChunkCount(vthread, 2);
            // Depths -n and -(n - 1) with an unrestricted count cross the chunk boundary.
            check("unmounted virtual thread with multiple chunks", vthread);
        } finally {
            resume(vthread, 2);
            vthread.join();
        }
        if (failure[0] != null) {
            throw new RuntimeException("Virtual thread failed", failure[0]);
        }
    }

    // Compare selected negative depths against the full trace, including
    // truncated results and a zero frame count.
    static void check(String what, Thread thread) {
        String[] full = stackTrace(thread, 0, 1024);
        if (full == null || full.length < DEPTH || full.length == 1024) {
            throw new RuntimeException(what + ": expected a full stack trace with " + DEPTH + " to 1023 frames, got "
                                       + (full == null ? "error " + lastError() : full.length));
        }
        int n = full.length;
        // Check shallow, middle, and full-stack suffixes.
        for (int k : new int[] { 1, 3, n / 2, n - 1, n }) {
            for (int maxCount : new int[] { 1024, 2, 0 }) {
                String[] tail = stackTrace(thread, -k, maxCount);
                if (tail == null) {
                    throw new RuntimeException(what + ": start_depth " + -k + " failed with " + lastError());
                }
                String[] expected = Arrays.copyOfRange(full, n - k, n - k + Math.min(k, maxCount));
                if (!Arrays.equals(withoutTopLocations(expected, n - k, thread),
                                   withoutTopLocations(tail, n - k, thread))) {
                    throw new RuntimeException(what + ": start_depth " + -k + ", max_count " + maxCount + ": "
                                               + tail.length + " frames, first " + (tail.length > 0 ? tail[0] : "<none>")
                                               + ", expected " + expected.length + ", first "
                                               + (expected.length > 0 ? expected[0] : "<none>"));
                }
            }
        }
        // Out-of-range depths must fail even when no frames are requested.
        for (int startDepth : new int[] { -(n + 1), Integer.MIN_VALUE }) {
            for (int maxCount : new int[] { 1024, 0 }) {
                if (stackTrace(thread, startDepth, maxCount) != null || lastError() != JVMTI_ERROR_ILLEGAL_ARGUMENT) {
                    throw new RuntimeException(what + ": start_depth " + startDepth + ", max_count " + maxCount
                                               + " did not fail with JVMTI_ERROR_ILLEGAL_ARGUMENT");
                }
            }
        }
        System.out.println(what + ": " + n + " frames");
    }

    // For the current thread, drops the locations at depths 0 and 1: the native method
    // making the call, and check(), which calls it from more than one place.
    static String[] withoutTopLocations(String[] frames, int firstDepth, Thread thread) {
        if (thread != null) {
            return frames;
        }
        String[] copy = frames.clone();
        for (int i = 0; i < copy.length && firstDepth + i < 2; i++) {
            copy[i] = copy[i].substring(0, copy[i].lastIndexOf('@'));
        }
        return copy;
    }
}
