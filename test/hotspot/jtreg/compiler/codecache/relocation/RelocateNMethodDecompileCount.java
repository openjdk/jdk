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
 * @test
 * @bug 8400391
 * @summary Relocating an nmethod with nmethod::relocate() should not count as a decompilation
 * @requires vm.compiler2.enabled & vm.opt.SegmentedCodeCache != false & vm.opt.DeoptimizeALot != true
 * @library /test/lib
 * @build jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI -Xbatch -XX:+SegmentedCodeCache
 *                   -XX:+UnlockExperimentalVMOptions -XX:+NMethodRelocation compiler.codecache.relocation.RelocateNMethodDecompileCount
 */

package compiler.codecache.relocation;

import java.lang.reflect.Method;

import jdk.test.lib.Asserts;
import jdk.test.whitebox.code.BlobType;
import jdk.test.whitebox.code.NMethod;
import jdk.test.whitebox.WhiteBox;

public class RelocateNMethodDecompileCount {

    private static final WhiteBox WHITE_BOX = WhiteBox.getWhiteBox();
    private static final Method method;
    private static final int C2_LEVEL = 4;

    static {
        try {
            method = RelocateNMethodDecompileCount.class.getMethod("func");
        } catch (NoSuchMethodException e) {
            throw new RuntimeException(e);
        }
    }

    public static void main(String[] args) {
        // Compile function
        compileFunc();

        // Get original nmethod
        NMethod origNmethod = NMethod.get(method, false);
        Asserts.assertNotNull(origNmethod);

        // Relocate
        WHITE_BOX.relocateNMethodFromMethod(method, BlobType.MethodNonProfiled.id);

        // Get relocated nmethod
        NMethod relocatedNMethod = NMethod.get(method, false);
        Asserts.assertNotNull(relocatedNMethod);

        // Ensure relocation occurred
        Asserts.assertNE(origNmethod.address, relocatedNMethod.address);

        // Verify relocation did not count as a decompilation
        Asserts.assertEQ(0, WHITE_BOX.getMethodDecompileCount(method));

        // Now actually deoptimize the method
        WHITE_BOX.deoptimizeMethod(method);

        // Ensure the decompile count was updated
        Asserts.assertEQ(1, WHITE_BOX.getMethodDecompileCount(method));
    }

    private static void compileFunc() {
        WHITE_BOX.enqueueMethodForCompilation(method, C2_LEVEL);

        if (WHITE_BOX.getMethodCompilationLevel(method) != C2_LEVEL) {
            throw new IllegalStateException("Method " + method + " is not compiled by C2.");
        }
    }

    public static void func() {}
}
