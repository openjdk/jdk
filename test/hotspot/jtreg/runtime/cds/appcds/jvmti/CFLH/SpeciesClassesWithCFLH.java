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
 *
 */

/*
 * @test id=static
 * @summary Archived BoundMethodHandle$Species_* classes have no classfile, so they must not be
 *          loaded from the archive while a JVMTI ClassFileLoadHook is enabled.
 * @bug 0000000
 * @requires vm.cds
 * @requires vm.jvmti
 * @library /test/lib
 * @build SpeciesClassesWithCFLH
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar SpeciesClassesWithCFLHApp
 * @run driver SpeciesClassesWithCFLH STATIC
 */

/*
 * @test id=dynamic
 * @bug 0000000
 * @requires vm.cds
 * @requires vm.jvmti
 * @library /test/lib
 * @build jdk.test.whitebox.WhiteBox SpeciesClassesWithCFLH
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar SpeciesClassesWithCFLHApp
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI -Xbootclasspath/a:. SpeciesClassesWithCFLH DYNAMIC
 */

/*
 * @test id=aot
 * @bug 0000000
 * @requires vm.cds.supports.aot.class.linking
 * @requires vm.jvmti
 * @library /test/lib
 * @build SpeciesClassesWithCFLH
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar SpeciesClassesWithCFLHApp
 * @run driver SpeciesClassesWithCFLH AOT
 */

/*
 * @test id=aot-linked
 * @summary With -XX:+AOTClassLinking, the archived species is loaded at startup, before the
 *          agent enables the CFLH. Make sure that still works.
 * @bug 0000000
 * @requires vm.cds.supports.aot.class.linking
 * @requires vm.jvmti
 * @library /test/lib
 * @build SpeciesClassesWithCFLH
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar SpeciesClassesWithCFLHApp
 * @run driver SpeciesClassesWithCFLH AOT aot-linked
 */

import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.Instrumentation;
import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.security.ProtectionDomain;
import java.util.ArrayList;
import jdk.test.lib.cds.CDSAppTester;
import jdk.test.lib.helpers.ClassFileInstaller;
import jdk.test.lib.process.OutputAnalyzer;

public class SpeciesClassesWithCFLH {
    static final String appJar = ClassFileInstaller.getJarPath("app.jar");
    static final String agentJar = "agent.jar";
    static final String mainClass = "SpeciesClassesWithCFLHApp";

    // MethodHandles.insertArguments() binds (Object, int, long, float, double) one by one,
    // so the app needs the species ...$Species_<L...>IJFD. The JDK itself never needs this one,
    // so it is loaded only when the app asks for it, after the agent has enabled the CFLH.
    static final String speciesLoaded = "BoundMethodHandle\\$Species_L+IJFD source: ";
    static final String speciesFromArchive = speciesLoaded + "shared objects file";

    public static void main(String[] args) throws Exception {
        String manifest = "Premain-Class: SpeciesClassesWithCFLHAgent\n";
        ClassFileInstaller.writeJar(agentJar,
                                    ClassFileInstaller.Manifest.fromString(manifest),
                                    "SpeciesClassesWithCFLHAgent",
                                    "SpeciesClassesWithCFLHAgent$NoOpTransformer");

        // In the AOT workflow, AOTClassLinking is enabled by default. Then all archived classes,
        // including the species, are loaded at startup, before the agent enables the CFLH. To
        // test loading the species after the CFLH is enabled, disable AOTClassLinking unless the
        // "aot-linked" variant is requested.
        boolean aotLinked = args.length > 1 && args[1].equals("aot-linked");
        Tester tester = new Tester(aotLinked);

        // Create the archive and check that the species is loaded from it when no
        // CFLH is enabled. Otherwise the run below would not test anything.
        tester.run(args[0]);

        // Same archive, with a -javaagent that registers a ClassFileTransformer. Before the fix,
        // the JVM crashed in KlassFactory::check_shared_class_file_load_hook() because
        // FileMapInfo::open_stream_for_jvmti() could not find the classfile of the species.
        tester.withAgent = true;
        tester.productionRun();
    }

    static class Tester extends CDSAppTester {
        final boolean aotLinked;
        boolean withAgent = false;

        public Tester(boolean aotLinked) {
            super(mainClass);
            this.aotLinked = aotLinked;
        }

        @Override
        public String classpath(RunMode runMode) {
            return appJar;
        }

        @Override
        public String[] vmArgs(RunMode runMode) {
            ArrayList<String> args = new ArrayList<>();
            args.add("-Xlog:class+load");
            if (isAOTWorkflow()) {
                // -javaagent implicitly adds java.instrument to the root modules. Use it in every run,
                // so the AOT cache matches the production run with the agent.
                args.add("--add-modules=java.instrument");
                if (!aotLinked) {
                    args.add("-XX:-AOTClassLinking");
                }
            }
            if (runMode.isProductionRun() && withAgent) {
                args.add("-javaagent:" + agentJar);
            }
            return args.toArray(new String[0]);
        }

        @Override
        public String[] appCommandLine(RunMode runMode) {
            return new String[] {
                mainClass,
            };
        }

        @Override
        public void checkExecution(OutputAnalyzer out, RunMode runMode) {
            if (runMode.isApplicationExecuted()) {
                out.shouldContain("SpeciesClassesWithCFLHApp result = x:1:2:3.0:4.0");
            }
            if (runMode.isProductionRun()) {
                out.shouldMatch(speciesLoaded);
                if (withAgent) {
                    out.shouldContain("SpeciesClassesWithCFLHAgent.premain");
                    if (aotLinked) {
                        // Loaded at startup, before the agent enabled the CFLH.
                        out.shouldMatch(speciesFromArchive);
                    } else {
                        // Generated again by the JDK, because the archive has no classfile for it.
                        out.shouldNotMatch(speciesFromArchive);
                    }
                } else {
                    out.shouldMatch(speciesFromArchive);
                }
            }
        }
    }
}

class SpeciesClassesWithCFLHAgent {
    public static void premain(String args, Instrumentation inst) {
        // Registering a transformer enables the ClassFileLoadHook.
        inst.addTransformer(new NoOpTransformer());
        System.out.println("SpeciesClassesWithCFLHAgent.premain");
    }

    static class NoOpTransformer implements ClassFileTransformer {
        @Override
        public byte[] transform(ClassLoader loader, String className, Class<?> classBeingRedefined,
                                ProtectionDomain protectionDomain, byte[] classfileBuffer) {
            return null; // Leave every class unchanged.
        }
    }
}

class SpeciesClassesWithCFLHApp {
    static String target(Object o, int i, long j, float f, double d) {
        return o + ":" + i + ":" + j + ":" + f + ":" + d;
    }

    public static void main(String[] args) throws Throwable {
        MethodHandle mh = MethodHandles.lookup().findStatic(SpeciesClassesWithCFLHApp.class, "target",
            MethodType.methodType(String.class, Object.class, int.class, long.class, float.class, double.class));
        MethodHandle bound = MethodHandles.insertArguments(mh, 0, "x", 1, 2L, 3.0f, 4.0d);
        String result = (String) bound.invokeExact();
        System.out.println("SpeciesClassesWithCFLHApp result = " + result);
    }
}
