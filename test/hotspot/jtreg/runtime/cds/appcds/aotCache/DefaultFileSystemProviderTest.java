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
 *
 */

/*
 * @test
 * @summary To avoid running user-defined providers in the assembly run,
 *          Properties with keys "((java)|(jdk)|(sun)).*[.]spi[.].*" should be ignored in the assembly run
 * @bug 8382093
 * @requires vm.cds.supports.aot.class.linking
 * @library /test/lib
 * @build DefaultFileSystemProviderTest
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar
 *                 DefaultFileSystemProviderApp
 *                 jdk.test.lib.nio.DummyFileSystemProvider
 * @run driver DefaultFileSystemProviderTest AOT
 */

import jdk.test.lib.cds.SimpleCDSAppTester;
import jdk.test.lib.process.OutputAnalyzer;

public class DefaultFileSystemProviderTest {
    static Class dummy = jdk.test.lib.nio.DummyFileSystemProvider.class;

    public static void main(String... args) throws Exception {
        SimpleCDSAppTester.of("DefaultFileSystemProviderTest")
            .addVmArgs("-Djava.nio.file.spi.DefaultFileSystemProvider=jdk.test.lib.nio.DummyFileSystemProvider", // should warn and ignore

                       "-Djava.foobar.spi.Foobar=Foobar", // should warn and ignore
                       "-Djdk.foobar.spi.Foobar=Foobar",  // should warn and ignore
                       "-Dsun.foobar.spi.Foobar=Foobar",  // should warn and ignore

                       "-Dxjava.foofoo.spi.Foofoo=Foofoo",// keep
                       "-Dxjdk.foofoo.spi.Foofoo=Foofoo", // keep
                       "-Dxsun.foofoo.spi.Foofoo=Foofoo", // keep

                       "-Djava.foofoo.psi.Foobar=Foobar", // keep
                       "-Djdk.foofoo.psi.Foobar=Foobar",  // keep
                       "-Dsun.foofoo.psi.Foobar=Foobar",  // keep

                       "-Xlog:aot+class=debug,class+init")
            .classpath("app.jar")
            .appCommandLine("DefaultFileSystemProviderApp")
            .setAssemblyChecker((OutputAnalyzer out) -> {
                    out.shouldContain("Initializing 'java/lang/Object'");
                    out.shouldNotContain("Initializing 'jdk/test/lib/nio/DummyFileSystemProvider'");

                    out.shouldContain("Incompatible property sun.foobar.spi.Foobar ignored when creating AOT cache");
                    out.shouldContain("Incompatible property jdk.foobar.spi.Foobar ignored when creating AOT cache");
                    out.shouldContain("Incompatible property java.foobar.spi.Foobar ignored when creating AOT cache");
                    out.shouldContain("Incompatible property java.nio.file.spi.DefaultFileSystemProvider ignored when creating AOT cache");

                    out.shouldNotMatch("Incompatible property.*foofoo");
                })
            .run(args);
    }
}

class DefaultFileSystemProviderApp {
    public static void main(String[] args) {
        System.out.println("HelloWorld");
    }
}
