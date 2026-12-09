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
 * @bug 8374807
 * @summary Regression test for -Xlog:deoptimization=debug -XX:-ProfileTraps
 *          -XX:-TieredCompilation -Xcomp crash
 * @modules java.base/jdk.internal.misc
 * @requires vm.debug
 * @run main/othervm -XX:-DisplayVMOutput -Xlog:deoptimization=debug -XX:-ProfileTraps
 *                   -XX:-TieredCompilation -Xcomp -Xbatch
 *                   -XX:CompileCommand=compileonly,compiler.uncommontrap.TestPrintDiagnosticsWithoutProfileTraps::test
 *                   compiler.uncommontrap.TestPrintDiagnosticsWithoutProfileTraps
 */

/*
 * @test
 * @bug 8374807
 * @summary Regression test for -Xlog:deoptimization=debug -XX:-ProfileTraps
 *          -XX:-TieredCompilation -Xcomp crash
 * @modules java.base/jdk.internal.misc
 * @requires vm.debug
 * @requires os.arch == "aarch64" | os.arch == "riscv64" | os.arch == "amd64"
 * @requires vm.compiler2.enabled
 * @run main/othervm -XX:-DisplayVMOutput -Xlog:deoptimization=debug -XX:-ProfileTraps
 *                   -XX:-TieredCompilation -Xcomp -Xbatch
 *                   -XX:CompileCommand=compileonly,compiler.uncommontrap.TestPrintDiagnosticsWithoutProfileTraps::test
 *                   -XX:+UnlockExperimentalVMOptions -XX:+PreferCallBasedUncommonTraps
 *                   compiler.uncommontrap.TestPrintDiagnosticsWithoutProfileTraps
 */

package compiler.uncommontrap;

import jdk.internal.misc.Unsafe;

public class TestPrintDiagnosticsWithoutProfileTraps {
    static final Unsafe UNSAFE=Unsafe.getUnsafe();
    static volatile long sink;

    static class TestSubClass {
        int f;
    }

    static void test(){
        // Trigger a deopt/uncommon-trap path while resolving the field offset.
        sink = UNSAFE.objectFieldOffset(TestSubClass.class,"f");
    }

    public static void main(String[] args) {
        test();
        System.out.println("passed");
    }
}
