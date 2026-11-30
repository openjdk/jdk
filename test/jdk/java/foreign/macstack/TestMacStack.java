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
 * @library ../ /test/lib
 * @requires os.name == "Mac OS X" & os.arch == "aarch64"
 * @run junit/othervm/native --enable-native-access=ALL-UNNAMED TestMacStack
 */

import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.MethodSource;

import java.lang.foreign.Arena;
import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.MemoryLayout;
import java.lang.foreign.SegmentAllocator;
import java.lang.foreign.StructLayout;
import java.lang.invoke.MethodHandle;
import java.util.concurrent.atomic.AtomicReference;
import java.util.stream.Stream;

// Mac AArch64 ABI tightly packs arguments on the stack
// Make sure that this happens correctly.
public class TestMacStack extends NativeTestHelper {

    static {
        System.loadLibrary("MacStack");
    }

    @ParameterizedTest
    @MethodSource("cases")
    public void test(String funcName, FunctionDescriptor baseFD, int checkIdx) throws Throwable {
        FunctionDescriptor upcallFD = baseFD.dropReturnLayout();
        FunctionDescriptor downcallFD = baseFD.insertArgumentLayouts(0, C_POINTER); // cb
        try (Arena arena = Arena.ofConfined()) {
            TestValue[] testValues = genTestArgs(baseFD, arena);
            MethodHandle mh = downcallHandle(funcName, downcallFD);
            if (mh.type().parameterType(0) == SegmentAllocator.class) {
                mh = mh.bindTo(arena); // for struct returns
            }

            AtomicReference<Object[]> capturedArgs = new AtomicReference<>();
            Object[] args = Stream.concat(
                Stream.of(makeArgSaverCB(upcallFD, arena, capturedArgs, -1)),
                Stream.of(testValues).map(TestValue::value)
            ).toArray();
            Object result = mh.invokeWithArguments(args);

            TestValue checkValue = testValues[checkIdx];
            checkValue.check(result);

            Object[] captured = capturedArgs.get();
            for (int i = 0; i < testValues.length; i++) {
                testValues[i].check(captured[i]);
            }
        }
    }

    private static final StructLayout S1 = MemoryLayout.structLayout(
        C_INT
    );
    private static final StructLayout S2 = MemoryLayout.structLayout(
        C_FLOAT
    );

    public static Object[][] cases() {
        return new Object[][]{
            {
                "stack_struct1",
                FunctionDescriptor.of(C_FLOAT,
                    C_DOUBLE, C_DOUBLE, C_DOUBLE, C_DOUBLE,
                    C_DOUBLE, C_DOUBLE, C_DOUBLE, C_DOUBLE,
                    C_FLOAT, S1, C_FLOAT),
                10
            },
            {
                "stack_struct2",
                FunctionDescriptor.of(S1,
                    C_LONG_LONG, C_LONG_LONG, C_LONG_LONG, C_LONG_LONG,
                    C_LONG_LONG, C_LONG_LONG, C_LONG_LONG, C_LONG_LONG,
                    C_INT, S1),
                9
            },
            {
                "stack_struct3",
                FunctionDescriptor.of(C_LONG_LONG,
                    C_LONG_LONG, C_LONG_LONG, C_LONG_LONG, C_LONG_LONG,
                    C_LONG_LONG, C_LONG_LONG, C_LONG_LONG, C_LONG_LONG,
                    C_INT, S1, C_LONG_LONG),
                10
            },
            {
                "stack_struct4",
                FunctionDescriptor.of(S2,
                        C_DOUBLE, C_DOUBLE, C_DOUBLE, C_DOUBLE,
                        C_DOUBLE, C_DOUBLE, C_DOUBLE, C_DOUBLE,
                        C_FLOAT, S2),
                9
            },
            {
                "stack_struct5",
                FunctionDescriptor.of(C_FLOAT,
                        C_DOUBLE, C_DOUBLE, C_DOUBLE, C_DOUBLE,
                        C_DOUBLE, C_DOUBLE, C_DOUBLE, C_DOUBLE,
                        C_FLOAT, S2, C_FLOAT),
                10
            },
        };
    }
}

