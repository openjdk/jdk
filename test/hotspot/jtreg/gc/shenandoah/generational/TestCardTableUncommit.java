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

package gc.shenandoah.generational;

import jdk.test.lib.Asserts;
import jdk.test.lib.dcmd.JMXExecutor;
import jdk.test.lib.process.OutputAnalyzer;

/*
 * @test id=private-slices
 * @bug 8397896
 * @summary Test that the card tables and object starts get uncommitted
 * @requires os.maxMemory > 4G
 * @requires vm.gc.Shenandoah
 * @requires vm.flagless
 * @library /test/lib
 * @run main/othervm
 *      -Xms64m -Xmx4g
 *      -XX:+UseShenandoahGC -XX:ShenandoahGCMode=generational
 *      -XX:NativeMemoryTracking=summary
 *      -XX:+UnlockExperimentalVMOptions -XX:ShenandoahUncommitDelay=10 -XX:ShenandoahUncommitDuration=10
 *      gc.shenandoah.generational.TestCardTableUncommit
 */

/*
 * @test id=shared-slices
 * @bug 8397896
 * @summary Test that the card tables and object starts get uncommitted
 * @requires os.maxMemory > 4G
 * @requires vm.gc.Shenandoah
 * @requires vm.flagless
 * @library /test/lib
 * @run main/othervm
 *      -Xms64m -Xmx4g
 *      -XX:+UseShenandoahGC -XX:ShenandoahGCMode=generational
 *      -XX:NativeMemoryTracking=summary
 *      -XX:+UnlockExperimentalVMOptions -XX:ShenandoahUncommitDelay=10 -XX:ShenandoahUncommitDuration=10
 *      -XX:ShenandoahRegionSize=512K
 *      gc.shenandoah.generational.TestCardTableUncommit
 */

public class TestCardTableUncommit {
    private static final long M = 1024 * 1024;
    private static final long MAX_COMMITTED = 8 * M;
    private static final long TARGET_ALLOC = 2048 * M;
    private static final int ALLOC_PER_CHUNK = 128 * 1024;
    private static final int SLOTS = (int) (TARGET_ALLOC / ALLOC_PER_CHUNK);
    private static byte[][] chunks;

    static long committedGCMemory() throws Exception {
        OutputAnalyzer output = new JMXExecutor().execute("VM.native_memory summary scale=1", true);
        String stdout = output.getStdout();
        int i = stdout.indexOf("GC (");
        if (i < 0) {
            throw new Exception("GC category not found.");
        }
        int start = stdout.indexOf("committed=", i);
        int end = stdout.indexOf(")", start);
        System.out.println("GC " + stdout.substring(start, end) + " bytes");
        String committed = stdout.substring(start + "committed=".length(), end);
        return Long.parseLong(committed);
    }

    public static void main(String[] args) throws Exception {
        Asserts.assertLessThan(committedGCMemory(), MAX_COMMITTED);
        chunks = new byte[SLOTS][];
        // With ~2G allocated, we expect the committed memory for the card tables
        // and object starts to be ~16M. Once we uncommit, we expect the total
        // committed GC memory to be less than MAX_COMMITTED (8M).
        for (int i = 0; i < SLOTS; i++) {
            chunks[i] = new byte[ALLOC_PER_CHUNK];
        }
        Asserts.assertGreaterThan(committedGCMemory(), MAX_COMMITTED);
        chunks = null;
        System.gc();

        long startTime = System.nanoTime();
        double elapsedSeconds = 0;
        while (elapsedSeconds <= 60 && committedGCMemory() > MAX_COMMITTED) {
            elapsedSeconds = (double) (System.nanoTime() - startTime) / 1e9;
            Thread.sleep(100);
        }
        Asserts.assertLessThan(committedGCMemory(), MAX_COMMITTED);
    }
}
