/*
 * Copyright (c) 2026, Intel Corporation. All rights reserved.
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

package compiler.intrinsics;

import java.util.Arrays;
import java.util.Random;
import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.HexFormat;

import jdk.test.lib.Utils;
import jdk.test.whitebox.WhiteBox;
import compiler.whitebox.CompilerWhiteBoxTest;
import compiler.lib.ir_framework.*;
import jtreg.SkippedException;

/*
 * @test
 * @bug 8394869
 * @summary fuzz test each ML-KEM intrinsic against its java equivalent
 * @key randomness
 * @modules java.base/com.sun.crypto.provider:+open
 * @requires os.simpleArch == "x64" & vm.cpu.features ~= ".*avx2.*"
 * @library /test/lib /
 * @build jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI
 *                   compiler.intrinsics.ML_KEM_Intrinsic_Test -XX:UseAVX=2 -Xbatch
 */
/*
 * @test
 * @bug 8394869
 * @summary fuzz test each ML-KEM intrinsic against its java equivalent
 * @key randomness
 * @modules java.base/com.sun.crypto.provider:+open
 * @library /test/lib /
 * @build jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI
 *                   compiler.intrinsics.ML_KEM_Intrinsic_Test -Xbatch
 */

public class ML_KEM_Intrinsic_Test {
    private static final Random rnd = Utils.getRandomInstance();
    private static long seed;
    private static final Class<?> kClazz = com.sun.crypto.provider.ML_KEM.class;
    private static SkippedException missingIntrinsics = null;

    // NOTE: for the @IR(counts = {IRNode.CALL_LEAF_NO_FP_OF_METHOD to work
    //       need "static final" and invokeExact
    private static final MethodHandle ntt, inverseNtt, mult, addPoly2, addPoly3,
            twelve2Sixteen, barrettReduce, nttJava, inverseNttJava, multJava,
            addPoly2Java, addPoly3Java, twelve2SixteenJava, barrettReduceJava;

    private static final short[] montZetasForVectorNttArr,
            montZetasForVectorInverseNttArr, montZetasForVectorNttMultArr;

    private static MethodHandle unreflect(boolean isIntrinsic, String name,
            Class<?>... parameterTypes) throws Throwable {
        Method m = kClazz.getDeclaredMethod(name, parameterTypes);

        m.setAccessible(true);
        MethodHandle r = MethodHandles.lookup().unreflect(m);

        if (isIntrinsic && !WhiteBox.getWhiteBox().isIntrinsicAvailable(m,
                CompilerWhiteBoxTest.COMP_LEVEL_FULL_OPTIMIZATION)) {
            missingIntrinsics = new SkippedException(m + " intrinsic is not available");
        }

        return r;
    }

    static {
        try {
            ntt = unreflect(true, "implKyberNtt", short[].class, short[].class);
            nttJava = unreflect(false, "implKyberNttJava", short[].class);
            inverseNtt = unreflect(true, "implKyberInverseNtt",
                    short[].class, short[].class);
            inverseNttJava = unreflect(false, "implKyberInverseNttJava",
                    short[].class);
            mult = unreflect(true, "implKyberNttMult",
                    short[].class, short[].class, short[].class, short[].class);
            multJava = unreflect(false, "implKyberNttMultJava",
                    short[].class, short[].class, short[].class);
            addPoly2 = unreflect(true, "implKyberAddPoly",
                    short[].class, short[].class, short[].class);
            addPoly2Java = unreflect(false, "implKyberAddPolyJava",
                    short[].class, short[].class, short[].class);
            addPoly3 = unreflect(true, "implKyberAddPoly",
                    short[].class, short[].class, short[].class, short[].class);
            addPoly3Java = unreflect(false, "implKyberAddPolyJava",
                    short[].class, short[].class, short[].class, short[].class);
            twelve2Sixteen = unreflect(true, "implKyber12To16",
                    byte[].class, int.class, short[].class, int.class);
            twelve2SixteenJava = unreflect(false, "implKyber12To16Java",
                    byte[].class, int.class, short[].class, int.class);
            barrettReduce = unreflect(true, "implKyberBarrettReduce",
                    short[].class);
            barrettReduceJava = unreflect(false, "implKyberBarrettReduceJava",
                    short[].class);

            Field f = kClazz.getDeclaredField("montZetasForVectorNttArr");
            f.setAccessible(true);
            montZetasForVectorNttArr = (short[]) f.get(null);

            f = kClazz.getDeclaredField("montZetasForVectorInverseNttArr");
            f.setAccessible(true);
            montZetasForVectorInverseNttArr = (short[]) f.get(null);

            f = kClazz.getDeclaredField("montZetasForVectorNttMultArr");
            f.setAccessible(true);
            montZetasForVectorNttMultArr = (short[]) f.get(null);
        } catch (Throwable e) {
            throw new RuntimeException(e);
        }
    }

    public static void main(String[] args) {
        if (missingIntrinsics != null) {
            // Skip test case (rather than fail) if we have no intrinsics to test
            throw missingIntrinsics;
        }

        TestFramework framework = new TestFramework();
        // @modules parameters arent passed to us in args, so add back
        framework.addFlags(
                "--add-opens=java.base/com.sun.crypto.provider=ALL-UNNAMED");
        framework.addFlags(args);
        framework.start();
    }

    @Run(test = {"kyberNtt", "kyberInverseNtt", "kyberNttMult", "kyberAddPoly2",
                 "kyberAddPoly3", "kyber12To16", "kyberBarrettReduce"})
    static void fuzz(RunInfo info) throws Throwable {
        seed = rnd.nextLong();
        // Hint: if a test fails, it prints the seed, so you can hardcode
        // it here to reproduce the failure
        rnd.setSeed(seed);
        // Note: it might be useful to increase this number during development of
        // new intrinsics
        final int repeat = info.isWarmUp() ? 1 : 100_000;

        // preallocate, to reduce GC
        short[] out1 = new short[ML_KEM_N];
        short[] out2 = new short[ML_KEM_N];
        short[] in1 = new short[ML_KEM_N];
        short[] in2 = new short[ML_KEM_N];
        short[] in3 = new short[ML_KEM_N];
        byte[] condensed = new byte[512];
        for (int i = 0; i < repeat; i++) {
            testNtt(out1, out2, i);
            testMult(out1, out2, in1, in2, i);
            testInverseNtt(out1, out2, i);
            testAddPoly2(out1, out2, in1, in2, i);
            testAddPoly3(out1, out2, in1, in2, in3, i);
            testBarrettReduce(out1, out2, i);
            test12To16(condensed, out1, out2, i);
        }
    }

    @Test
    @IR(counts = {IRNode.CALL_LEAF_NO_FP_OF_METHOD, "# kyberNtt ", "= 1"})
    static int kyberNtt(short[] coeffs, short[] zetas) throws Throwable {
        return (int) ntt.invokeExact(coeffs, zetas);
    }

    @Test
    @IR(counts = {IRNode.CALL_LEAF_NO_FP_OF_METHOD, "# kyberInverseNtt ", "= 1"})
    static int kyberInverseNtt(short[] coeffs, short[] zetas) throws Throwable {
        return (int) inverseNtt.invokeExact(coeffs, zetas);
    }

    @Test
    @IR(counts = {IRNode.CALL_LEAF_NO_FP_OF_METHOD, "# kyberNttMult ", "= 1"})
    static int kyberNttMult(short[] result, short[] ntta, short[] nttb,
            short[] zetas) throws Throwable {
        return (int) mult.invokeExact(result, ntta, nttb, zetas);
    }

    @Test
    @IR(counts = {IRNode.CALL_LEAF_NO_FP_OF_METHOD, "# kyberAddPoly_2 ", "= 1"})
    static int kyberAddPoly2(short[] result, short[] a, short[] b)
            throws Throwable {
        return (int) addPoly2.invokeExact(result, a, b);
    }

    @Test
    @IR(counts = {IRNode.CALL_LEAF_NO_FP_OF_METHOD, "# kyberAddPoly_3 ", "= 1"})
    static int kyberAddPoly3(short[] result, short[] a, short[] b, short[] c)
            throws Throwable {
        return (int) addPoly3.invokeExact(result, a, b, c);
    }

    @Test
    @IR(counts = {IRNode.CALL_LEAF_NO_FP_OF_METHOD, "# kyber12To16 ", "= 1"})
    static int kyber12To16(byte[] condensed, int index, short[] parsed,
            int parsedLength) throws Throwable {
        return (int) twelve2Sixteen.invokeExact(condensed, index, parsed,
                parsedLength);
    }

    @Test
    @IR(counts = {IRNode.CALL_LEAF_NO_FP_OF_METHOD, "# kyberBarrettReduce ", "= 1"})
    static int kyberBarrettReduce(short[] coeffs) throws Throwable {
        return (int) barrettReduce.invokeExact(coeffs);
    }

    public static void testNtt(short[] coeffs1, short[] coeffs2, int i)
            throws Throwable {
        // implKyberNtt mutates its argument in place, so give each version
        // an independent copy of the same random input.
        for (int j = 0; j < ML_KEM_N; j++) {
            coeffs1[j] = coeffs2[j] = (short) rnd.nextInt(ML_KEM_Q);
        }

        kyberNtt(coeffs1, montZetasForVectorNttArr);
        nttJava.invoke(coeffs2);

        if (!Arrays.equals(coeffs1, coeffs2)) {
            // The Java version and the intrinsic version need not produce
            // the exact same result (although usually they do); it is enough
            // if the corresponding array elements are congruent modulo ML_KEM_Q
            boolean modQequal = true;
            for (int j = 0; j < ML_KEM_N; j++) {
                if (coeffs1[j] != coeffs2[j]) {
                    modQequal &= (((coeffs1[j] - coeffs2[j]) % ML_KEM_Q) == 0);
                }
            }
            if (!modQequal) {
                throw new RuntimeException("[Seed " + seed + "@" + i
                        + "] Result Ntt mismatch: "
                        + formatOf(coeffs1) + "\n != " + formatOf(coeffs2));
            }
        }
    }

    public static void testInverseNtt(short[] coeffs1, short[] coeffs2, int i)
            throws Throwable {
        for (int j = 0; j < ML_KEM_N; j++) {
            coeffs1[j] = coeffs2[j] = (short) (rnd.nextInt(2 * ML_KEM_Q) - ML_KEM_Q);
        }

        kyberInverseNtt(coeffs1, montZetasForVectorInverseNttArr);
        inverseNttJava.invoke(coeffs2);

        if (!Arrays.equals(coeffs1, coeffs2)) {
            // The Java version and the intrinsic version need not produce
            // the exact same result (although usually they do); it is enough
            // if the corresponding array elements are congruent modulo ML_KEM_Q
            boolean modQequal = true;
            for (int j = 0; j < ML_KEM_N; j++) {
                if (coeffs1[j] != coeffs2[j]) {
                    modQequal &= (((coeffs1[j] - coeffs2[j]) % ML_KEM_Q) == 0);
                }
            }
            if (!modQequal) {
                throw new RuntimeException("[Seed " + seed + "@" + i
                        + "] Result InverseNtt mismatch: "
                        + formatOf(coeffs1) + "\n != " + formatOf(coeffs2));
            }
        }
    }

    public static void testMult(short[] prod1, short[] prod2, short[] ntta,
            short[] nttb, int i) throws Throwable {
        for (int j = 0; j < ML_KEM_N; j++) {
            ntta[j] = (short) rnd.nextInt(ML_KEM_Q);
            nttb[j] = (short) rnd.nextInt(ML_KEM_Q);
        }

        kyberNttMult(prod1, ntta, nttb, montZetasForVectorNttMultArr);
        multJava.invoke(prod2, ntta, nttb);

        if (!Arrays.equals(prod1, prod2)) {
            // The Java version and the intrinsic version need not produce
            // the exact same result (although usually they do); it is enough
            // if the corresponding array elements are congruent modulo ML_KEM_Q
            boolean modQequal = true;
            for (int j = 0; j < ML_KEM_N; j++) {
                if (prod1[j] != prod2[j]) {
                    modQequal &= (((prod1[j] - prod2[j]) % ML_KEM_Q) == 0);
                }
            }
            if (!modQequal) {
                throw new RuntimeException("[Seed " + seed + "@" + i
                        + "] Result mult mismatch: "
                        + formatOf(prod1) + "\n != " + formatOf(prod2)
                        + "\n ntta = " + formatOf(ntta)
                        + "\n nttb = " + formatOf(nttb));
            }
        }
    }

    public static void testAddPoly2(short[] sum1, short[] sum2, short[] a,
            short[] b, int i) throws Throwable {
        for (int j = 0; j < ML_KEM_N; j++) {
            sum1[j] = sum2[j] = (short) (rnd.nextInt(2 * ML_KEM_Q) - ML_KEM_Q);
            a[j] = (short) (rnd.nextInt(2 * ML_KEM_Q) - ML_KEM_Q);
            b[j] = (short) (rnd.nextInt(2 * ML_KEM_Q) - ML_KEM_Q);
        }

        kyberAddPoly2(sum1, a, b);
        addPoly2Java.invoke(sum2, a, b);

        if (!Arrays.equals(sum1, sum2)) {
            throw new RuntimeException("[Seed " + seed + "@" + i
                    + "] Result AddPoly2 mismatch: "
                    + formatOf(sum1) + "\n != " + formatOf(sum2)
                    + "\n b = " + formatOf(b));
        }
    }

    public static void testAddPoly3(short[] sum1, short[] sum2, short[] a,
            short[] b, short[] c, int i) throws Throwable {
        for (int j = 0; j < ML_KEM_N; j++) {
            a[j] = (short) (rnd.nextInt(2 * ML_KEM_Q) - ML_KEM_Q);
            b[j] = (short) (rnd.nextInt(2 * ML_KEM_Q) - ML_KEM_Q);
            c[j] = (short) (rnd.nextInt(2 * ML_KEM_Q) - ML_KEM_Q);
        }

        kyberAddPoly3(sum1, a, b, c);
        addPoly3Java.invoke(sum2, a, b, c);

        if (!Arrays.equals(sum1, sum2)) {
            throw new RuntimeException("[Seed " + seed + "@" + i
                    + "] Result AddPoly3 mismatch: "
                    + formatOf(sum1) + "\n != " + formatOf(sum2)
                    + "\n a = " + formatOf(a)
                    + "\n b = " + formatOf(b)
                    + "\n c = " + formatOf(c));
        }
    }

    public static void testBarrettReduce(short[] coeffs1, short[] coeffs2, int i)
            throws Throwable {
        // implKyberBarrettReduce mutates its argument in place, so give each
        // version an independent copy of the same random input. The intrinsic
        // matches the Java version over the whole short range, so this fuzzes
        // wider than the > -ML_KEM_Q inputs the real callers produce.
        for (int j = 0; j < ML_KEM_N; j++) {
            coeffs1[j] = coeffs2[j] = (short) rnd.nextInt();
        }

        kyberBarrettReduce(coeffs1);
        barrettReduceJava.invoke(coeffs2);

        if (!Arrays.equals(coeffs1, coeffs2)) {
            throw new RuntimeException("[Seed " + seed + "@" + i
                    + "] Result BarrettReduce mismatch: "
                    + formatOf(coeffs1) + "\n != " + formatOf(coeffs2));
        }
    }

    public static void test12To16(byte[] condensed, short[] parsed1,
            short[] parsed2, int i) throws Throwable {
        int index = rnd.nextInt(condensed.length - 3 * ML_KEM_N / 2 + 1);
        for (int j = 0; j < condensed.length; j++) {
            condensed[j] = (byte) rnd.nextInt();
        }

        kyber12To16(condensed, index, parsed1, ML_KEM_N);
        twelve2SixteenJava.invoke(condensed, index, parsed2, ML_KEM_N);

        // Both only repack bits, so the results have to match exactly
        if (!Arrays.equals(parsed1, parsed2)) {
            throw new RuntimeException("[Seed " + seed + "@" + i
                    + "] Result 12To16 mismatch: "
                    + formatOf(parsed1) + "\n != " + formatOf(parsed2)
                    + "\n index = " + index
                    + "\n condensed = " + HexFormat.of().formatHex(condensed));
        }
    }

    private static CharSequence formatOf(short[] arr) {
        StringBuilder b = new StringBuilder(arr.length*4);
        HexFormat hex = HexFormat.of();
        for (int j = 0; j<arr.length; j++) {
            b.append(hex.toHexDigits(arr[j]));
        }
        return b.toString();
    }

    // Copied constants from com.sun.crypto.provider.ML_KEM
    private static final int ML_KEM_N = 256;
    private static final int ML_KEM_Q = 3329;
}
