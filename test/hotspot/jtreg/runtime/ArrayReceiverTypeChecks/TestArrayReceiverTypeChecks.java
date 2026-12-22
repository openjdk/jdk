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
 * @test id=default
 * @bug 8398448
 * @summary Test that we can invoke clone() on an array regardless of
 *          the interface type specified for the clone() method descriptor.
 * @comment In default compilation mode the testcase need not fail without
 *          the fix.
 * @compile CanClone.java CloneCaller.jasm
 * @run main/othervm TestArrayReceiverTypeChecks
 */

/*
 * @test id=c1
 * @comment Exercises the C1 pathway to the failing assertion.
 * @requires vm.compiler1.enabled
 * @compile CanClone.java CloneCaller.jasm
 * @run main/othervm -Xcomp -XX:TieredStopAtLevel=1 TestArrayReceiverTypeChecks
 */

/*
 * @test id=c2
 * @comment Exercises the C2 pathway to the failing assertion.
 * @requires vm.compiler2.enabled
 * @compile CanClone.java CloneCaller.jasm
 * @run main/othervm -Xcomp -XX:-TieredCompilation
 *                   -XX:+UnlockDiagnosticVMOptions
 *                   -XX:DisableIntrinsic=_clone TestArrayReceiverTypeChecks
 */

public class TestArrayReceiverTypeChecks {

    public static void main(String[] args) {
        Object copy = CloneCaller.cloneVirtual(new Object[10]);
    }
}
