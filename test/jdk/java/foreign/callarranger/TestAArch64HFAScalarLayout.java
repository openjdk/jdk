/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
 *  DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 *  This code is free software; you can redistribute it and/or modify it
 *  under the terms of the GNU General Public License version 2 only, as
 *  published by the Free Software Foundation.
 *
 *  This code is distributed in the hope that it will be useful, but WITHOUT
 *  ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 *  FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 *  version 2 for more details (a copy is included in the LICENSE file that
 *  accompanied this code).
 *
 *  You should have received a copy of the GNU General Public License version
 *  2 along with this work; if not, write to the Free Software Foundation,
 *  Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 *   Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 *  or visit www.oracle.com if you need additional information or have any
 *  questions.
 *
 */

/*
 * @test
 * @compile platform/PlatformLayouts.java
 * @modules java.base/jdk.internal.foreign
 *          java.base/jdk.internal.foreign.abi
 *          java.base/jdk.internal.foreign.abi.aarch64
 * @run junit TestAArch64HFAScalarLayout
 */

import jdk.internal.foreign.abi.aarch64.TypeClass;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.MethodSource;

import java.lang.foreign.GroupLayout;
import java.lang.foreign.SequenceLayout;
import java.lang.foreign.StructLayout;
import java.lang.foreign.UnionLayout;
import java.lang.foreign.ValueLayout;
import java.util.Optional;
import java.util.stream.Stream;

import static java.lang.foreign.MemoryLayout.*;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static platform.PlatformLayouts.AArch64.*;

public class TestAArch64HFAScalarLayout {

    public record TestCase(GroupLayout layout, boolean isHFA, ValueLayout scalarLayout, long count) {
        static TestCase notHfa(GroupLayout gl) {
            return new TestCase(gl, false, null, 0);
        }
        static TestCase hfa(GroupLayout gl, ValueLayout layout, long count) {
            return new TestCase(gl, true, layout, count);
        }
    }

    @ParameterizedTest
    @MethodSource("cases")
    public void test(TestCase testCase) {
        Optional<TypeClass.HFAScalarLayout> layoutOpt = TypeClass.hfaScalarLayout(testCase.layout());

        if (!testCase.isHFA()) {
            assertTrue(layoutOpt.isEmpty());
            return;
        }

        TypeClass.HFAScalarLayout layout = layoutOpt.orElseThrow();
        assertEquals(testCase.scalarLayout(), layout.layout());
        assertEquals(testCase.count(), layout.count());
    }

    public static Stream<TestCase> cases() {
        SequenceLayout zeroLengthSequence = sequenceLayout(0, C_FLOAT);
        StructLayout emptyStruct = structLayout(zeroLengthSequence);
        UnionLayout emptyUnion = unionLayout(zeroLengthSequence);
        StructLayout emptyStructDouble = structLayout(sequenceLayout(0, C_DOUBLE));
        StructLayout structWithEmptySequence = structLayout(C_FLOAT, zeroLengthSequence);
        UnionLayout unionWithEmptySequence = unionLayout(C_FLOAT, zeroLengthSequence);
        return Stream.of(
            // empty groups
            TestCase.notHfa(structLayout()),
            TestCase.notHfa(unionLayout()),
            TestCase.notHfa(emptyStruct),
            TestCase.notHfa(emptyUnion),
            TestCase.notHfa(emptyStructDouble),
            // 4 floats
            TestCase.hfa(structLayout(C_FLOAT, C_FLOAT, C_FLOAT, C_FLOAT), C_FLOAT, 4),
            // too many floats
            TestCase.notHfa(structLayout(C_FLOAT, C_FLOAT, C_FLOAT, C_FLOAT, C_FLOAT)),
            // 4 doubles
            TestCase.hfa(structLayout(C_DOUBLE, C_DOUBLE, C_DOUBLE, C_DOUBLE), C_DOUBLE, 4),
            // too many doubles
            TestCase.notHfa(structLayout(C_DOUBLE, C_DOUBLE, C_DOUBLE, C_DOUBLE, C_DOUBLE)),
            // zero-length sequence in non-empty group
            TestCase.notHfa(structWithEmptySequence),
            TestCase.notHfa(unionLayout(C_FLOAT, zeroLengthSequence)),
            TestCase.notHfa(structLayout(C_FLOAT, sequenceLayout(0, emptyStruct))),
            TestCase.notHfa(structLayout(C_FLOAT, sequenceLayout(0, sequenceLayout(2, C_FLOAT)))),
            // empty groups are skipped
            TestCase.hfa(structLayout(C_FLOAT, emptyStruct), C_FLOAT, 1),
            TestCase.hfa(structLayout(C_FLOAT, emptyUnion), C_FLOAT, 1),
            TestCase.hfa(unionLayout(C_FLOAT, emptyStruct), C_FLOAT, 1),
            TestCase.hfa(unionLayout(C_FLOAT, emptyUnion), C_FLOAT, 1),
            TestCase.hfa(structLayout(C_FLOAT, sequenceLayout(1, emptyStruct)), C_FLOAT, 1),
            TestCase.hfa(structLayout(sequenceLayout(2, C_FLOAT), emptyStructDouble), C_FLOAT, 2),
            // sequences are not skipped
            TestCase.notHfa(structLayout(C_FLOAT, sequenceLayout(2, zeroLengthSequence))),
            // nested non-empty group with zero-length sequence
            TestCase.notHfa(structLayout(C_FLOAT, structWithEmptySequence)),
            TestCase.notHfa(structLayout(C_FLOAT, unionWithEmptySequence)),
            // with padding
            TestCase.notHfa(structLayout(C_FLOAT, paddingLayout(4), emptyStructDouble)),
            // union of 2 4 float groups
            TestCase.hfa(unionLayout(sequenceLayout(4, C_FLOAT), structLayout(C_FLOAT, C_FLOAT, C_FLOAT, C_FLOAT)), C_FLOAT, 4),
            // sequence of 2 float group
            TestCase.hfa(structLayout(sequenceLayout(2, structLayout(C_FLOAT, C_FLOAT))), C_FLOAT, 4),
            // struct with union field
            TestCase.hfa(structLayout(unionLayout(C_FLOAT, sequenceLayout(3, C_FLOAT)), C_FLOAT), C_FLOAT, 4),
            // union of sequences
            TestCase.hfa(unionLayout(C_FLOAT, sequenceLayout(3, C_FLOAT)), C_FLOAT, 3),
            TestCase.hfa(unionLayout(sequenceLayout(3, C_FLOAT), C_FLOAT), C_FLOAT, 3),
            // too many floats in element layout
            TestCase.notHfa(structLayout(sequenceLayout(3, structLayout(C_FLOAT, C_FLOAT)))),
            // mismatched float types
            TestCase.notHfa(structLayout(C_DOUBLE, C_FLOAT, C_FLOAT)),
            TestCase.notHfa(unionLayout(C_FLOAT, C_DOUBLE)),
            // not a float type
            TestCase.notHfa(unionLayout(C_FLOAT, C_INT))
        );
    }
}
