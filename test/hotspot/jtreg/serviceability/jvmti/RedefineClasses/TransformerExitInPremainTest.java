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

/**
 * @test
 * @bug 8385823
 * @summary Exit in premain shouldn't block shutdown process.
 * @requires vm.jvmti
 * @requires vm.flagless
 * @library /test/lib
 * @modules java.instrument
 * @run driver ${test.main.class}
 */

import jdk.test.lib.process.ProcessTools;
import jdk.test.lib.helpers.ClassFileInstaller;

import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.Instrumentation;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.security.ProtectionDomain;

public class TransformerExitInPremainTest {

    private static String manifest = "Premain-Class: " +
                    TransformerExitInPremainTest.Agent.class.getName() + "\n";

    public static void main(String args[]) throws Throwable {
        // The JVMTI vm_death spin loop lasts 60 seconds. Set up a 30
        // second deadline to detect excessive spinning.
        long deadline_ns = 30L * 1000 * 1000 * 1000;

        String agentJar = buildAgent();
        ProcessBuilder pb =
            ProcessTools.createLimitedTestJavaProcessBuilder("-javaagent:" + agentJar,
                                                             TransformerExitInPremainTest.Agent.class.getName());
        long start = System.nanoTime();
        ProcessTools.executeProcess(pb).shouldHaveExitValue(0);
        long end = System.nanoTime();
        if (end - start > deadline_ns) {
            throw new Error("VM exit blocking potentially detected: " + (end - start));
        }
    }

    private static String buildAgent() throws Exception {
        Path jar = Files.createTempFile(Paths.get("."), null, ".jar");
        String jarPath = jar.toAbsolutePath().toString();
        ClassFileInstaller.writeJar(jarPath,
                ClassFileInstaller.Manifest.fromString(manifest),
                TransformerExitInPremainTest.Agent.class.getName());
        return jarPath;
    }


    public static class Agent {

        public static void premain(String agentArgs, Instrumentation inst) throws Exception {
            inst.addTransformer(new ClassFileTransformer() {
                @Override
                public byte[] transform(ClassLoader loader, String name,
                                        Class<?> classBeingRedefined,
                                        ProtectionDomain protectionDomain,
                                        byte[] bytes) {
                    if ("Dummy".equals(name)) {
                        // The JVMTI callback chain is:
                        // VMInit
                        // --> ClassFileLoadHook
                        System.exit(0);
                    }
                    return null;
                }
            });
            Class.forName("Dummy");
            throw new RuntimeException("Should exit in transform()");
        }

        public static void main(String[] args) throws Exception {
            throw new RuntimeException("Should exit in premain()/transform()");
        }
    }
}

class Dummy {}
