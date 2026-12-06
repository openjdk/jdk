/*
 * Copyright Amazon.com Inc. or its affiliates. All Rights Reserved.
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

/*
 * @test id=default
 * @summary Multi-threaded CAS allocation stress with default alloc regions
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 *
 * @run main/othervm -XX:+UseShenandoahGC -XX:+UnlockDiagnosticVMOptions -XX:+UnlockExperimentalVMOptions
 *      -XX:+ShenandoahVerify -Xmx512m -Xms512m
 *      TestCASAllocContention
 */

/*
 * @test id=single-slot
 * @summary Force all mutator and collector threads onto a single alloc region slot
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 *
 * @run main/othervm -XX:+UseShenandoahGC -XX:+UnlockDiagnosticVMOptions -XX:+UnlockExperimentalVMOptions
 *      -XX:ShenandoahMutatorAllocRegions=1 -XX:ShenandoahCollectorAllocRegions=1
 *      -XX:+ShenandoahVerify -Xmx512m -Xms512m
 *      TestCASAllocContention
 */

/*
 * @test id=many-slots
 * @summary All 32 alloc region slots instantiated for both partitions
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 * @requires os.maxMemory > 2G
 *
 * @run main/othervm -XX:+UseShenandoahGC -XX:+UnlockDiagnosticVMOptions -XX:+UnlockExperimentalVMOptions
 *      -XX:ShenandoahMutatorAllocRegions=32 -XX:ShenandoahCollectorAllocRegions=32
 *      -XX:ShenandoahRegionSize=256K -XX:+ShenandoahVerify -Xmx2g -Xms2g
 *      TestCASAllocContention
 */

/*
 * @test id=generational-default
 * @summary Default alloc regions with generational mode
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 *
 * @run main/othervm -XX:+UseShenandoahGC -XX:+UnlockDiagnosticVMOptions -XX:+UnlockExperimentalVMOptions
 *      -XX:ShenandoahGCMode=generational
 *      -XX:+ShenandoahVerify -Xmx512m -Xms512m
 *      TestCASAllocContention
 */

/*
 * @test id=generational-single-slot
 * @summary Generational mode with a single mutator and collector alloc region slot
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 *
 * @run main/othervm -XX:+UseShenandoahGC -XX:+UnlockDiagnosticVMOptions -XX:+UnlockExperimentalVMOptions
 *      -XX:ShenandoahGCMode=generational
 *      -XX:ShenandoahMutatorAllocRegions=1 -XX:ShenandoahCollectorAllocRegions=1
 *      -XX:ShenandoahOldCollectorAllocRegions=1
 *      -XX:+ShenandoahVerify -Xmx512m -Xms512m
 *      TestCASAllocContention
 */

/*
 * @test id=generational-many-slots
 * @summary Generational mode with all 32 slots instantiated
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 * @requires os.maxMemory > 2G
 *
 * @run main/othervm -XX:+UseShenandoahGC -XX:+UnlockDiagnosticVMOptions -XX:+UnlockExperimentalVMOptions
 *      -XX:ShenandoahGCMode=generational -XX:ShenandoahRegionSize=256K
 *      -XX:ShenandoahMutatorAllocRegions=32 -XX:ShenandoahCollectorAllocRegions=32
 *      -XX:ShenandoahOldCollectorAllocRegions=32
 *      -XX:+ShenandoahVerify -Xmx2g -Xms2g
 *      TestCASAllocContention
 */

/*
 * @test id=no-tlab
 * @summary Shared (non-LAB) CAS allocation path via -XX:-UseTLAB exercises allocate_atomic
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 *
 * @run main/othervm -XX:+UseShenandoahGC -XX:+UnlockDiagnosticVMOptions -XX:+UnlockExperimentalVMOptions
 *      -XX:-UseTLAB -XX:+ShenandoahVerify -Xmx512m -Xms512m
 *      TestCASAllocContention
 */

/*
 * @test id=no-tlab-single-slot
 * @summary Shared CAS path with single alloc region slot (maximum contention on allocate_atomic)
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 *
 * @run main/othervm -XX:+UseShenandoahGC -XX:+UnlockDiagnosticVMOptions -XX:+UnlockExperimentalVMOptions
 *      -XX:-UseTLAB -XX:ShenandoahMutatorAllocRegions=1
 *      -XX:+ShenandoahVerify -Xmx512m -Xms512m
 *      TestCASAllocContention
 */

/*
 * @test id=no-tlab-generational
 * @summary Shared CAS path in generational mode
 * @bug 8361099
 * @requires vm.gc.Shenandoah
 *
 * @run main/othervm -XX:+UseShenandoahGC -XX:+UnlockDiagnosticVMOptions -XX:+UnlockExperimentalVMOptions
 *      -XX:-UseTLAB -XX:ShenandoahGCMode=generational
 *      -XX:+ShenandoahVerify -Xmx512m -Xms512m
 *      TestCASAllocContention
 */

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Spawns many concurrent allocator threads and checks that none crash or trip an assertion under
 * sustained CAS contention, and that every worker finished its allocation loop with a non-trivial
 * tally. The real correctness check is +ShenandoahVerify, which runs throughout, so heap
 * corruption or accounting drift surfaces as a verification failure.
 *
 * Thread count and duration are deliberately modest so that slow CI hosts do not hit
 * OutOfMemoryError when the allocation rate outruns GC throughput under +ShenandoahVerify.
 */
public class TestCASAllocContention {

    // Wall-clock budget per run, kept short so the test fits the default jtreg timeout and does
    // not allocate faster than GC can reclaim on slow CI hosts.
    static final long DURATION_NANOS = 5L * 1_000_000_000L;

    // Object sizes. These are TLAB allocations unless run with -XX:-UseTLAB.
    static final int[] SIZES = { 16, 64, 256, 1024 };

    // Cap threads so GC can keep up on small heaps. We want contention on the allocator's slot
    // array, not an allocation versus GC race.
    static final int MAX_THREADS = 8;

    // Per-worker retention slot, kept live so each worker's rolling window is not optimized away.
    // One slot per worker rather than a shared field, so the retention pressure holds across all
    // workers at once.
    static Object[] sinks;

    // First unexpected throwable raised by any worker, most likely OutOfMemoryError on a slow CI
    // host. Rethrown from main so the real failure surfaces instead of the "contention was not
    // sustained" check, which would otherwise fire because the worker never completed.
    static volatile Throwable workerError;

    public static void main(String[] args) throws Exception {
        int nThreads = Math.min(MAX_THREADS, Math.max(2, Runtime.getRuntime().availableProcessors()));
        System.out.println("Spawning " + nThreads + " allocator threads for "
                           + (DURATION_NANOS / 1_000_000_000L) + " seconds");

        CountDownLatch startGate = new CountDownLatch(1);
        CountDownLatch doneGate = new CountDownLatch(nThreads);
        AtomicLong totalAllocs = new AtomicLong();
        AtomicLong totalBytes = new AtomicLong();
        // Workers that ran the full allocation loop and published their tallies. A worker that
        // exits early never increments this, so the assert below catches it.
        AtomicLong completedWorkers = new AtomicLong();

        sinks = new Object[nThreads];
        Thread[] threads = new Thread[nThreads];
        for (int i = 0; i < nThreads; i++) {
            final int id = i;
            threads[i] = new Thread(() -> {
                try {
                    startGate.await();
                    long allocs = 0;
                    long bytes = 0;
                    long deadline = System.nanoTime() + DURATION_NANOS;
                    int sizeIdx = id % SIZES.length;
                    // Small rolling window, enough retention to exercise the collector's CAS
                    // alloc path without growing the live set.
                    Object[] window = new Object[4];
                    int wIdx = 0;
                    while (System.nanoTime() < deadline) {
                        int sz = SIZES[sizeIdx];
                        byte[] obj = new byte[sz];
                        // Write something so the allocation is not optimized away.
                        obj[0] = (byte) allocs;
                        obj[sz - 1] = (byte) id;
                        window[wIdx] = obj;
                        wIdx = (wIdx + 1) & 3;
                        allocs++;
                        bytes += sz;
                        // Rotate sizes so one thread covers the whole mix over time.
                        if ((allocs & 0xff) == 0) {
                            sizeIdx = (sizeIdx + 1) % SIZES.length;
                        }
                    }
                    sinks[id] = window;  // publish so window is not optimized away
                    totalAllocs.addAndGet(allocs);
                    totalBytes.addAndGet(bytes);
                    completedWorkers.incrementAndGet();
                } catch (InterruptedException ie) {
                    Thread.currentThread().interrupt();
                } catch (Throwable t) {
                    // Record the first real failure so main can rethrow it as the actual cause
                    // rather than masking it behind the completion check.
                    workerError = t;
                } finally {
                    doneGate.countDown();
                }
            }, "allocator-" + i);
            threads[i].setDaemon(true);
            threads[i].start();
        }

        startGate.countDown();
        doneGate.await();

        long allocs = totalAllocs.get();
        long bytes = totalBytes.get();
        long completed = completedWorkers.get();
        System.out.println("Total allocs across threads: " + allocs);
        System.out.println("Total bytes across threads:  " + bytes);
        System.out.println("Workers completed:           " + completed + "/" + nThreads);

        // If a worker died with an unexpected throwable, most plausibly OutOfMemoryError on a
        // slow CI host, report that rather than letting the check below blame lost contention.
        if (workerError != null) {
            throw new IllegalStateException("Worker thread failed during allocation", workerError);
        }

        // +ShenandoahVerify runs throughout and fails the test on heap corruption or accounting
        // drift. The asserts below only catch a silently broken run, where every worker bails out
        // early or the allocation loop is optimized away, which would pass without exercising the
        // allocator at all.

        // Every worker must have completed its loop and published its tally. An early exit means
        // contention was not sustained for the full run.
        if (completed != nThreads) {
            throw new IllegalStateException("Only " + completed + " of " + nThreads
                                            + " workers completed; contention was not sustained");
        }
        // One smallest object per worker is the floor on total bytes. A real multi-second run
        // allocates far more, so this only rejects a no-op run.
        long minExpectedBytes = (long) nThreads * SIZES[0];
        if (bytes < minExpectedBytes) {
            throw new IllegalStateException("Recorded " + bytes + " bytes, expected at least "
                                            + minExpectedBytes);
        }
        if (allocs < nThreads) {
            throw new IllegalStateException("Recorded " + allocs + " allocations across "
                                            + nThreads + " workers; allocation loop did not run");
        }
    }
}
