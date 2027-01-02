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
 * @test
 * @summary ClassLoader.isRegisteredAsParallelCapable() should work correctly
 * @bug 8398809
 * @requires vm.cds.supports.aot.class.linking
 * @library /test/lib
 * @build ParallelCapableLoaders
 * @run driver jdk.test.lib.helpers.ClassFileInstaller -jar app.jar ParallelCapableLoadersApp MySecureClassLoader MyURLClassLoader
 * @run driver ParallelCapableLoaders AOT
 */

import java.net.URL;
import java.net.URLClassLoader;
import java.security.SecureClassLoader;

import jdk.test.lib.cds.SimpleCDSAppTester;
import jdk.test.lib.process.OutputAnalyzer;

public class ParallelCapableLoaders {
    public static void main(String... args) throws Exception {
        SimpleCDSAppTester.of("ParallelCapableLoaders")
            .classpath("app.jar")
            .appCommandLine("ParallelCapableLoadersApp")
            .run(args);
    }
}

class MySecureClassLoader extends SecureClassLoader {
    static final boolean OK = registerAsParallelCapable();
}

class MyURLClassLoader extends URLClassLoader {
    static final boolean OK = registerAsParallelCapable();
    MyURLClassLoader() {
        super(new URL[0]);
    }
}

class ParallelCapableLoadersApp {
    public static void main(String[] args) {
        test("URLClassLoader", new URLClassLoader(new URL[0]).isRegisteredAsParallelCapable());
        test("subclass of SecureClassLoader", MySecureClassLoader.OK);
        test("subclass of URLClassLoader", MyURLClassLoader.OK);
        test("app loader", ClassLoader.getSystemClassLoader().isRegisteredAsParallelCapable());
    }
    static void test(String loader, boolean success) {
        if (!success) {
            throw new RuntimeException(loader + " should have been registered as parallel capable");
        }
    }
}
