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
 * @summary [AArch64] Acquire ordering must be preserved when an atomic-add
 *          result is unused: the LSE ldaddal/swpal destination must be a
 *          real register, not zr.
 * @requires os.arch == "aarch64"
 * @run driver TestUnusedAtomicAdd
 */

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.charset.StandardCharsets;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * SKELETON — local test scaffolding, NOT final OpenJDK contribution text.
 *
 * Strategy: this bug is a register-allocation-level defect (the Rt operand of
 * LDADDAL/SWPAL is zr when the atomic result is dead). The IR framework cannot
 * assert on alloc-free registers, so this test compiles a tiny method with a
 * discarded getAndAdd/getAndSet result, dumps C2 assembly, and asserts that
 * the LSE instruction's destination register is NOT zr.
 *
 * Uses only the JDK standard library (java.lang.ProcessBuilder), so it
 * compiles with plain javac and needs no jtreg /test/lib dependency.
 *
 * Place under: test/hotspot/jtreg/compiler/c2/aarch64/TestUnusedAtomicAdd.java
 *
 * IMPORTANT — before trusting this test, verify the discriminator:
 *   1. Run against a build WITHOUT the fix: the assertion MUST fail
 *      (ldaddal ... , wzr / swpal ... , wzr present).
 *   2. Run against a build WITH the fix: it MUST pass
 *      (destination is a real register such as w8).
 * If step 1 passes, the test is vacuous and must not be contributed.
 */
public class TestUnusedAtomicAdd {

    static volatile int counter;

    static final VarHandle COUNTER;
    static {
        try {
            COUNTER = MethodHandles.lookup()
                .findStaticVarHandle(TestUnusedAtomicAdd.class, "counter", int.class);
        } catch (ReflectiveOperationException e) {
            throw new ExceptionInInitializerError(e);
        }
    }

    /**
     * The result of getAndAdd is discarded. C2 lowers this to an LSE
     * atomic-add with the old value dead; without the fix the Rt operand is zr.
     * Uses a VarHandle (not `counter += 1`) because the observed reproducer
     * lowers through VarHandle.getAndAdd -> GetAndAddNode -> ldaddal.
     */
    static void addUnused() {
        COUNTER.getAndAdd(1); // return value discarded
    }

    public static void main(String[] args) throws Throwable {
        // Re-exec this same class in a child JVM with PrintAssembly enabled.
        // TieredCompilation off => C2; UseLSE on => LSE path is exercised.
        String javaBin = System.getProperty("java.home") + "/bin/java";

        ProcessBuilder pb = new ProcessBuilder(
            javaBin,
            "-XX:+UnlockDiagnosticVMOptions",
            "-XX:-TieredCompilation",
            "-XX:+UseLSE",
            "-XX:CompileThreshold=1",
            "-XX:+PrintAssembly",
            "-XX:+PrintCompilation",
            "-XX:CompileCommand=print,*TestUnusedAtomicAdd.addUnused",
            "-cp", System.getProperty("java.class.path"),
            Driver.class.getName());

        Process p = pb.start();
        String output = drain(p);
        int exit = p.waitFor();
        if (exit != 0) {
            throw new AssertionError("child JVM exited with " + exit + ":\n" + output);
        }

        // TODO: narrow to the addUnused method block (between its
        // "Compiled method (c2)" header and the next one) before matching,
        // to avoid picking up unrelated ldaddal from other methods.
        checkLseDestinationNotZr(output, "ldaddal");
        // NOTE: getAndSet on an int may lower to swpal with a real register
        // even before the fix (observed: swpal w12, w12). Only enable this
        // assertion once a reproducer that yields swpal ..., wzr is found.
        // checkLseDestinationNotZr(output, "swpal");

        System.out.println("TestUnusedAtomicAdd: ok");
    }

    /** Drain stdout+stderr concurrently to avoid pipe-buffer deadlock. */
    private static String drain(Process p) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        Thread t1 = copy(p.getInputStream(), out);
        Thread t2 = copy(p.getErrorStream(), out);
        t1.join();
        t2.join();
        return out.toString(StandardCharsets.UTF_8);
    }

    private static Thread copy(final InputStream in, final ByteArrayOutputStream out) {
        Thread t = new Thread(() -> {
            byte[] buf = new byte[8192];
            int n;
            try {
                while ((n = in.read(buf)) != -1) {
                    out.write(buf, 0, n);
                }
            } catch (Exception ex) {
                // ignore; the assertion in main reports any problem
            }
        });
        t.start();
        return t;
    }

    /**
     * Assert that every <mnemonic> line for the target method has a real
     * destination (old-value) register, i.e. not wzr/xzr. AArch64 syntax:
     *   ldaddal <Ws>, <Wt>, [<Xn>]   /   swpal <Ws>, <Wt>, [<Xn>]
     * <Wt> is the second operand; zr (wzr/xzr) means the acquire load is lost.
     */
    private static void checkLseDestinationNotZr(String asm, String mnemonic) {
        Pattern p = Pattern.compile(
            "\\b" + mnemonic + "\\s+(\\w+)\\s*,\\s*(\\w+)\\s*,\\s*\\[");
        Matcher m = p.matcher(asm);
        int seen = 0;
        while (m.find()) {
            seen++;
            String dst = m.group(2).toLowerCase();
            if (dst.equals("wzr") || dst.equals("xzr") || dst.equals("zr")) {
                throw new AssertionError(
                    "Acquire lost: " + mnemonic + " uses zr as destination: " + m.group(0));
            }
        }
        if (seen == 0) {
            // Diagnose WHY nothing matched, so the failure is actionable.
            StringBuilder d = new StringBuilder();
            d.append("No ").append(mnemonic).append(" emitted. Diagnostics:\n");
            d.append("  hsdis load failed : ")
             .append(asm.toLowerCase().contains("hsdis") ? "YES (install hsdis-aarch64.so)"
                                                         : "no explicit message").append('\n');
            d.append("  'Compiled method' : ")
             .append(asm.contains("Compiled method") ? "present" : "ABSENT (method not printed/compiled)")
             .append('\n');
            d.append("  'addUnused' in out: ")
             .append(asm.contains("addUnused") ? "present" : "ABSENT (CompileCommand did not match)")
             .append('\n');
            d.append("  'Loading hsdis'  : ")
             .append(asm.contains("Loading hsdis") ? "present" : "absent").append('\n');
            // Show first 40 lines of captured output for context.
            String[] lines = asm.split("\\R");
            d.append("---- first ").append(Math.min(40, lines.length)).append(" lines ----\n");
            for (int i = 0; i < Math.min(40, lines.length); i++) {
                d.append(lines[i]).append('\n');
            }
            throw new AssertionError(d.toString());
        }
    }

    /** Runs the target method enough times to trigger C2 compilation. */
    public static class Driver {
        public static void main(String[] args) {
            for (int i = 0; i < 20_000; i++) {
                addUnused();
            }
        }
    }
}
