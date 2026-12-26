/*
 * Copyright (c) 2026, Alessandro Autiero. All rights reserved.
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
 * @bug 8365196
 * @summary A gather whose bounds check and load read separate copies of the index vector loads
 *          only what the check accepted.
 * @requires (os.arch == "amd64" | os.arch == "x86_64") & vm.compiler2.enabled
 * @modules java.base/jdk.internal.misc jdk.incubator.vector
 * @library /test/lib /
 * @run main/othervm/timeout=300 --add-modules jdk.incubator.vector
 *      compiler.runtime.safepoints.TestGatherIndexCopies
 */

/*
 * @test id=forced
 * @bug 8365196
 * @summary The same with AvoidLosableStateAtTraps on.
 * @requires (os.arch == "amd64" | os.arch == "x86_64") & vm.compiler2.enabled
 * @modules java.base/jdk.internal.misc jdk.incubator.vector
 * @library /test/lib /
 * @run main/othervm/timeout=300 -XX:+UnlockDiagnosticVMOptions -XX:+AvoidLosableStateAtTraps
 *      --add-modules jdk.incubator.vector
 *      compiler.runtime.safepoints.TestGatherIndexCopies
 */

/*
 * @test id=protects
 * @bug 8365196
 * @summary With AvoidLosableStateAtTraps, the index vector that the bounds check of the gather reads
 *          after the raw access is protected.
 * @requires (os.arch == "amd64" | os.arch == "x86_64") & vm.compiler2.enabled & vm.flagless
 * @requires vm.cpu.features ~= ".*avx2.*"
 * @modules java.base/jdk.internal.misc jdk.incubator.vector
 * @library /test/lib /
 * @run driver compiler.runtime.safepoints.TestGatherIndexCopies protects
 */

/*
 * @test id=fault
 * @bug 8365196
 * @summary The bounds check of a gather after a raw access that takes a resumed page error must see
 *          the index lanes that the gather loads. Needs an administrator, -Dtest.xstate.vhd=true and
 *          -Dtest.xstate.fill=true.
 * @requires os.family == "windows" & (os.arch == "amd64" | os.arch == "x86_64") & vm.compiler2.enabled
 * @requires vm.cpu.features ~= ".*avx2.*"
 * @modules java.base/jdk.internal.misc jdk.incubator.vector
 * @library /test/lib /
 * @build compiler.runtime.safepoints.ExceptionXState compiler.runtime.safepoints.TestCheckedVectorsAtRawAccesses
 * @comment Without on-stack replacement, so that the kernel runs compiled from its first iteration.
 * @run main/othervm/native/timeout=600 -XX:UseAVX=2 -XX:-TieredCompilation -Xbatch -XX:-UseOnStackReplacement
 *      -XX:CompileCommand=dontinline,*TestGatherIndexCopies::*Kernel
 *      --add-modules jdk.incubator.vector --enable-native-access=ALL-UNNAMED
 *      compiler.runtime.safepoints.TestGatherIndexCopies fault
 */

/*
 * @test id=protects512
 * @bug 8365196
 * @summary The same as id=protects for the gather of 512-bit vectors and opmask registers.
 * @requires (os.arch == "amd64" | os.arch == "x86_64") & vm.compiler2.enabled & vm.flagless
 * @requires vm.cpu.features ~= ".*avx512f.*" & vm.cpu.features ~= ".*avx512vl.*"
 * @modules java.base/jdk.internal.misc jdk.incubator.vector
 * @library /test/lib /
 * @run driver compiler.runtime.safepoints.TestGatherIndexCopies protects512
 */

/*
 * @test id=fault512
 * @bug 8365196
 * @summary The page error test of id=fault with 512-bit vectors and opmask registers: the index
 *          lane that the check must reject is in the upper half of a zmm register.
 * @requires os.family == "windows" & (os.arch == "amd64" | os.arch == "x86_64") & vm.compiler2.enabled
 * @requires vm.cpu.features ~= ".*avx512f.*" & vm.cpu.features ~= ".*avx512vl.*"
 * @modules java.base/jdk.internal.misc jdk.incubator.vector
 * @library /test/lib /
 * @build compiler.runtime.safepoints.ExceptionXState compiler.runtime.safepoints.TestCheckedVectorsAtRawAccesses
 * @run main/othervm/native/timeout=600 -XX:UseAVX=3 -XX:-TieredCompilation -Xbatch -XX:-UseOnStackReplacement
 *      -XX:CompileCommand=dontinline,*TestGatherIndexCopies::*Kernel
 *      --add-modules jdk.incubator.vector --enable-native-access=ALL-UNNAMED
 *      compiler.runtime.safepoints.TestGatherIndexCopies fault512
 */

package compiler.runtime.safepoints;

import java.lang.foreign.Arena;
import java.lang.foreign.MemorySegment;
import java.nio.channels.FileChannel;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.Arrays;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;
import jdk.internal.misc.Unsafe;
import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.process.ProcessTools;
import jtreg.SkippedException;

/*
 * The kernel gathers from one of two arrays with a loop-invariant index vector. The leaf call to
 * Math.sin, across which no vector stays in a register, keeps the index vector on the stack. In
 * each iteration the compare that computes the offset of the raw read reloads it into a register,
 * and the bounds check of the gather, after the read, reads that register. Fourteen vectors loaded
 * after the check raise the register pressure, so the gather itself reloads the stack copy, which
 * was written before the loop (C2 with -XX:UseAVX=2 emits this code).
 *
 * So the check and the load read different copies. If a resumed page error at the raw read zeroes
 * the upper lanes of the register, a check that reads it passes an index that the load then reads
 * intact from the stack. In "fault" mode the read of one iteration takes a page error, and from that
 * iteration on the kernel selects the smaller array, for which lane 7 of the index is out of range:
 * the check must fail, and the gather must not run.
 *
 * gatherKernel512 is the same with 512-bit vectors (C2 with -XX:UseAVX=3: the compares write opmask
 * registers, and thirty vectors are needed to fill the 32 vector registers). Its bad index lane is
 * lane 15, in the upper half of a zmm register.
 */
public class TestGatherIndexCopies {
    static final VectorSpecies<Integer> S = IntVector.SPECIES_256;
    static final VectorSpecies<Integer> S512 = IntVector.SPECIES_512;
    static final Unsafe U = Unsafe.getUnsafe();
    static final boolean FILL = Boolean.getBoolean("test.xstate.fill");

    static final int ITERS = 256;
    static final int LIMIT = 1000;
    static final long UNSET = Long.MIN_VALUE;

    // The gather selects SMALL whenever sel[i] is set; index 60 is in range for BIG only.
    static final int[] SMALL = new int[32];
    static final int[] BIG = new int[64];
    static final int[] WEIGHTS = new int[16 * 14 + 16];
    static final int[] WEIGHTS512 = new int[32 * 30 + 32];
    static {
        for (int j = 0; j < SMALL.length; j++) {
            SMALL[j] = 1000 + j;
        }
        for (int j = 0; j < BIG.length; j++) {
            BIG[j] = 2000 + j;
        }
        for (int j = 0; j < WEIGHTS.length; j++) {
            WEIGHTS[j] = j % 5 + 1;
        }
        for (int j = 0; j < WEIGHTS512.length; j++) {
            WEIGHTS512[j] = j % 5 + 1;
        }
    }

    static IntVector weight(int x, int k) {
        return IntVector.fromArray(S, WEIGHTS, 8 * ((x >>> k) & 1) + 16 * k);
    }

    static void gatherKernel(long base, long[] pos, int[] ix, int[] lim, int[] sel, double[] angles,
                             long[] got, long[] mixed, int iters) {
        if (FILL) {
            ExceptionXState.fillBelowStack();
        }
        for (int i = 0; i < iters; i++) {
            // The same vector as the index vector of the gather below
            IntVector v = IntVector.fromArray(S, ix, 0).add(0);
            double d = Math.sin(angles[i]);
            if (d > 1.5) {
                throw new Error("sin");
            }
            int c = v.compare(VectorOperators.GT, lim[i] + (int) d).trueCount();
            int x = U.getInt(base + pos[i] + 4L * c);
            int[] a = (sel[i] | (x & 2)) != 0 ? SMALL : BIG;
            IntVector w0 = weight(x, 0), w1 = weight(x, 1), w2 = weight(x, 2), w3 = weight(x, 3);
            IntVector w4 = weight(x, 4), w5 = weight(x, 5), w6 = weight(x, 6), w7 = weight(x, 7);
            IntVector w8 = weight(x, 8), w9 = weight(x, 9), w10 = weight(x, 10), w11 = weight(x, 11);
            IntVector w12 = weight(x, 12), w13 = weight(x, 13);
            IntVector r = IntVector.fromArray(S, a, 0, ix, 0);
            got[i] = r.lane(7);
            mixed[i] = r.mul(w0).add(w1).mul(w2).add(w3).mul(w4).add(w5).mul(w6).add(w7).mul(w8).add(w9)
                        .mul(w10).add(w11).mul(w12).add(w13).reduceLanesToLong(VectorOperators.ADD);
        }
    }

    static IntVector weight512(int x, int k) {
        return IntVector.fromArray(S512, WEIGHTS512, 16 * ((x >>> k) & 1) + 32 * k);
    }

    static void gatherKernel512(long base, long[] pos, int[] ix, int[] lim, int[] sel, double[] angles,
                                long[] got, long[] mixed, int iters) {
        if (FILL) {
            ExceptionXState.fillBelowStack();
        }
        for (int i = 0; i < iters; i++) {
            // The same vector as the index vector of the gather below
            IntVector v = IntVector.fromArray(S512, ix, 0).add(0);
            double d = Math.sin(angles[i]);
            if (d > 1.5) {
                throw new Error("sin");
            }
            int c = v.compare(VectorOperators.GT, lim[i] + (int) d).trueCount();
            int x = U.getInt(base + pos[i] + 4L * c);
            int[] a = (sel[i] | (x & 2)) != 0 ? SMALL : BIG;
            IntVector w0 = weight512(x, 0), w1 = weight512(x, 1), w2 = weight512(x, 2), w3 = weight512(x, 3);
            IntVector w4 = weight512(x, 4), w5 = weight512(x, 5), w6 = weight512(x, 6), w7 = weight512(x, 7);
            IntVector w8 = weight512(x, 8), w9 = weight512(x, 9), w10 = weight512(x, 10), w11 = weight512(x, 11);
            IntVector w12 = weight512(x, 12), w13 = weight512(x, 13), w14 = weight512(x, 14), w15 = weight512(x, 15);
            IntVector w16 = weight512(x, 16), w17 = weight512(x, 17), w18 = weight512(x, 18), w19 = weight512(x, 19);
            IntVector w20 = weight512(x, 20), w21 = weight512(x, 21), w22 = weight512(x, 22), w23 = weight512(x, 23);
            IntVector w24 = weight512(x, 24), w25 = weight512(x, 25), w26 = weight512(x, 26), w27 = weight512(x, 27);
            IntVector w28 = weight512(x, 28), w29 = weight512(x, 29);
            IntVector r = IntVector.fromArray(S512, a, 0, ix, 0);
            got[i] = r.lane(15);
            mixed[i] = r.mul(w0).add(w1).mul(w2).add(w3).mul(w4).add(w5).mul(w6).add(w7).mul(w8).add(w9)
                        .mul(w10).add(w11).mul(w12).add(w13).mul(w14).add(w15).mul(w16).add(w17).mul(w18)
                        .add(w19).mul(w20).add(w21).mul(w22).add(w23).mul(w24).add(w25).mul(w26).add(w27)
                        .mul(w28).add(w29).reduceLanesToLong(VectorOperators.ADD);
        }
    }

    static void gather(boolean wide, long base, Arguments a, int[] ix) {
        if (wide) {
            gatherKernel512(base, a.pos, ix, a.lim, a.sel, a.angles, a.got, a.mixed, ITERS);
        } else {
            gatherKernel(base, a.pos, ix, a.lim, a.sel, a.angles, a.got, a.mixed, ITERS);
        }
    }

    static void check(boolean ok, String what) {
        if (!ok) {
            throw new RuntimeException(what);
        }
    }

    // Arguments that select BIG before badFrom and SMALL from it on. The bad index vectors have one lane
    // in range for BIG only: lane 7 for the 256-bit kernel, lane 15 for the 512-bit one.
    static final class Arguments {
        final long[] pos = new long[ITERS];
        final int[] lim = new int[ITERS];
        final int[] sel = new int[ITERS];
        final double[] angles = new double[ITERS];
        final long[] got = new long[ITERS];
        final long[] mixed = new long[ITERS];
        final int[] ix = { 3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 8, 9, 7, 9, 3 };
        final int[] badIx = { 3, 1, 4, 1, 5, 9, 2, 60, 5, 3, 5, 8, 9, 7, 9, 3 };
        final int[] badIx512 = { 3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 8, 9, 7, 9, 60 };

        int[] badIx(boolean wide) {
            return wide ? badIx512 : badIx;
        }

        Arguments(int badFrom) {
            Arrays.fill(lim, LIMIT);
            Arrays.fill(got, UNSET);
            for (int i = 0; i < ITERS; i++) {
                pos[i] = 4L * i;
                // Both arrays without bad arguments, so that the selection is not a branch.
                sel[i] = badFrom > ITERS ? i & 1 : (i < badFrom ? 0 : 1);
            }
        }
    }

    static String kernelName(boolean wide) {
        return wide ? "gatherKernel512" : "gatherKernel";
    }

    static void good(boolean wide, long base) {
        Arguments a = new Arguments(ITERS + 1);
        gather(wide, base, a, a.ix);
        int last = wide ? 15 : 7;
        for (int i = 0; i < ITERS; i++) {
            int[] from = a.sel[i] != 0 ? SMALL : BIG;
            check(a.got[i] == from[a.ix[last]], kernelName(wide) + ": lane " + last + " is " + a.got[i] + " at " + i);
        }
    }

    static void bad(boolean wide, long base) {
        final int badFrom = ITERS / 2;
        Arguments a = new Arguments(badFrom);
        try {
            gather(wide, base, a, a.badIx(wide));
            throw new RuntimeException(kernelName(wide) + ": no IndexOutOfBoundsException");
        } catch (IndexOutOfBoundsException expected) {
        }
        for (int i = 0; i < ITERS; i++) {
            check(i < badFrom ? a.got[i] == BIG[60] : a.got[i] == UNSET,
                  kernelName(wide) + ": last lane is " + a.got[i] + " at " + i);
        }
    }

    static void run(boolean wide, int rounds, boolean withBad) {
        try (Arena arena = Arena.ofConfined()) {
            long base = arena.allocate(4 * ITERS + 64, 64).address();
            for (int round = 0; round < rounds; round++) {
                good(wide, base);
                if (withBad && round % 32 == 31) {
                    bad(wide, base);
                }
            }
        }
    }

    static void protects(boolean wide) throws Exception {
        String kernel = kernelName(wide);
        OutputAnalyzer out = ProcessTools.executeTestJava(
            "-XX:+UnlockDiagnosticVMOptions", "-XX:+AvoidLosableStateAtTraps", "-XX:-TieredCompilation", "-Xbatch",
            "-XX:CompileCommand=compileonly,*TestGatherIndexCopies::" + kernel,
            "-XX:CompileCommand=inline,*TestGatherIndexCopies::weight*", wide ? "-XX:UseAVX=3" : "-XX:UseAVX=2",
            "-Xlog:jit+compilation=debug", "-Dtest.xstate.fill=false",
            "--add-modules", "jdk.incubator.vector", "--add-exports", "java.base/jdk.internal.misc=ALL-UNNAMED",
            TestGatherIndexCopies.class.getName(), wide ? "child512" : "child");
        out.shouldHaveExitValue(0);
        out.shouldMatch("no-trap: [0-9]+ raw accesses of " + kernel + " kill the mask registers, "
                        + "[1-9][0-9]* values protected for their checks");
        out.shouldNotContain("retrying");
        out.shouldNotContain("no copy for");
    }

    static final long PAGE = 4096;
    static final long FILE_SIZE = 64 * PAGE * 16;

    static void fault(boolean wide) throws Exception {
        if (!Boolean.getBoolean("test.xstate.vhd")) {
            throw new SkippedException("needs -Dtest.xstate.vhd=true and an administrator: it creates a virtual disk");
        }
        if (!FILL) {
            // The kernel plants the stale header only with this property.
            throw new SkippedException("needs -Dtest.xstate.fill=true");
        }
        System.out.println("Native probe: " + ExceptionXState.probe());
        Path dir = Files.createTempDirectory(Path.of("").toAbsolutePath(), "vhd").normalize();
        Path vhd = dir.resolve("xstate.vhd");
        char letter = TestCheckedVectorsAtRawAccesses.freeLetter();
        String select = "select vdisk file=\"" + vhd + "\"";
        TestCheckedVectorsAtRawAccesses.diskpart(dir, "create vdisk file=\"" + vhd + "\" maximum=64 type=fixed", select,
                                                 "attach vdisk", "create partition primary",
                                                 "format fs=ntfs quick label=xstate", "assign letter=" + letter);
        Path file = Path.of(letter + ":\\data.bin");
        boolean attached = true;
        try (Arena arena = Arena.ofShared()) {
            Files.write(file, new byte[(int) FILE_SIZE]);
            // Reattach so that no page of the file is in memory.
            TestCheckedVectorsAtRawAccesses.diskpart(dir, select, "detach vdisk");
            TestCheckedVectorsAtRawAccesses.diskpart(dir, select, "attach vdisk");
            if (!Files.exists(file)) {
                throw new SkippedException("the volume did not come back as " + letter + ":");
            }
            MemorySegment mapped;
            try (FileChannel channel = FileChannel.open(file, StandardOpenOption.READ)) {
                mapped = channel.map(FileChannel.MapMode.READ_ONLY, 0, FILE_SIZE, arena);
            }
            // Compile the kernel, reading the first page of the file and memory of its own. Only with
            // good arguments: a failing check that the profile has seen boxes the index vector for
            // its exception message, which keeps it on the stack.
            long firstPage = mapped.address();
            long own = arena.allocate(4 * ITERS + 64, 64).address();
            for (int round = 0; round < 8000; round++) {
                good(wide, own);
                good(wide, firstPage);
            }
            TestCheckedVectorsAtRawAccesses.diskpart(dir, select, "detach vdisk");
            attached = false;

            final int faultAt = ITERS / 2;
            Arguments a = new Arguments(faultAt);
            a.pos[faultAt] = 200 * PAGE;
            String outcome;
            try {
                gather(wide, firstPage, a, a.badIx(wide));
                outcome = "returned";
            } catch (IndexOutOfBoundsException | InternalError e) {
                outcome = e.getClass().getSimpleName();
            }
            long lane = a.got[faultAt];
            String copies = lane == UNSET ? "the check failed, nothing was gathered"
                          : lane == SMALL[0] ? "the check passed and the gather read index 0 (one zeroed copy)"
                          : "the check passed and the gather read index 60 of a 32-element array (two copies): " + lane;
            System.out.println(kernelName(wide) + ": " + outcome + ", lane " + (wide ? 15 : 7)
                               + " of the faulting iteration: " + copies
                               + " (page error in iteration " + faultAt + ")");

            // Verify that the page really was unreadable.
            boolean error = false;
            try {
                U.getInt(firstPage + 300 * PAGE);
            } catch (InternalError e) {
                error = true;
            }
            System.out.println("page error on an untouched page: " + error);
            if (!error) {
                throw new SkippedException("reading the detached file took no page error");
            }
            if (lane != UNSET) {
                throw new RuntimeException("the bounds check of the gather passed in the iteration of the page error: " + copies);
            }
        } finally {
            if (attached) {
                try {
                    TestCheckedVectorsAtRawAccesses.diskpart(dir, select, "detach vdisk");
                } catch (Exception | Error ignored) {
                }
            }
            try {
                Files.deleteIfExists(vhd);
            } catch (Exception ignored) {
            }
        }
    }

    public static void main(String[] args) throws Exception {
        String mode = args.length > 0 ? args[0] : "";
        switch (mode) {
            case "protects" -> protects(false);
            case "protects512" -> protects(true);
            case "fault" -> fault(false);
            case "fault512" -> fault(true);
            case "child" -> run(false, 12_000, false);
            case "child512" -> run(true, 12_000, false);
            default -> {
                int rounds = Integer.getInteger("rounds", 2_000);
                run(false, rounds, true);
                // Without 512-bit vectors in hardware the kernel would run the slow Java fallbacks.
                if (IntVector.SPECIES_PREFERRED.length() >= S512.length()) {
                    run(true, rounds, true);
                }
            }
        }
    }
}
