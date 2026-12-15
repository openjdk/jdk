/*
 * Copyright (c) 2026 SAP SE. All rights reserved.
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
 * @summary Test for known problems with the bytecode simulation during construction
 *          of the NPE message.
 * @bug 8399868
 * @library /test/lib
 * @compile BytecodeSimulationHelper.jasm
 * @run main/othervm -XX:+ShowCodeDetailsInExceptionMessages BytecodeSimulationTest
 */

import jdk.test.lib.Asserts;

public class BytecodeSimulationTest {

    public static void main(String[] args) throws Exception {
        testLdcBytecodes();
        testSwitchBytecodes();
    }

    public static void testLdcBytecodes() {
        try {
            BytecodeSimulationHelper.testMethodHandleInLdc();
            Asserts.fail();
        } catch (NullPointerException e) {
            Asserts.assertEquals("Cannot invoke \"Object.notify()\" because \"BytecodeSimulationHelper.nullField\" is null", e.getMessage());
        }
        try {
            BytecodeSimulationHelper.testMethodTypeInLdc();
            Asserts.fail();
        } catch (NullPointerException e) {
            Asserts.assertEquals("Cannot invoke \"Object.notify()\" because \"BytecodeSimulationHelper.nullField\" is null", e.getMessage());
        }

        // Prepare the ldc tag to be MethodTypeInError.
        try {
            BytecodeSimulationHelper.testMethodTypeInErrorInLdc(true);
            Asserts.fail();
        } catch (LinkageError e) {
            // Expected
        }

        try {
            BytecodeSimulationHelper.testMethodTypeInErrorInLdc(false);
            Asserts.fail();
        } catch (NullPointerException e) {
            Asserts.assertEquals("Cannot invoke \"Object.notify()\" because \"BytecodeSimulationHelper.nullField\" is null", e.getMessage());
        }

        // Prepare the ldc tag to be MethodHandleInError.
        try {
            BytecodeSimulationHelper.testMethodHandleInErrorInLdc(true);
            Asserts.fail();
        } catch (LinkageError e) {
            // Expected
        }

        try {
            BytecodeSimulationHelper.testMethodHandleInErrorInLdc(false);
            Asserts.fail();
        } catch (NullPointerException e) {
            Asserts.assertEquals("Cannot invoke \"Object.notify()\" because \"BytecodeSimulationHelper.nullField\" is null", e.getMessage());
        }

        // Prepare the ldc tag to be DynamicInError.
        try {
            BytecodeSimulationHelper.testDynamicInErrorInLdc(true);
            Asserts.fail();
        } catch (LinkageError e) {
            // Expected
        }

        try {
            BytecodeSimulationHelper.testDynamicInErrorInLdc(false);
            Asserts.fail();
        } catch (NullPointerException e) {
            Asserts.assertEquals("Cannot invoke \"Object.notify()\" because \"BytecodeSimulationHelper.nullField\" is null", e.getMessage());
        }
    }

    public static void testSwitchBytecodes() {
        try {
            BytecodeSimulationHelper.testTableswitchDoesntFallThrough();
            Asserts.fail();
        } catch (NullPointerException e) {
            Asserts.assertEquals("Cannot invoke \"Object.notify()\" because \"BytecodeSimulationHelper.nullField\" is null", e.getMessage());
        }

        try {
            BytecodeSimulationHelper.testLookupswitchDoesntFallThrough();
            Asserts.fail();
        } catch (NullPointerException e) {
            Asserts.assertEquals("Cannot invoke \"Object.notify()\" because \"BytecodeSimulationHelper.nullField\" is null", e.getMessage());
        }
    }
}
