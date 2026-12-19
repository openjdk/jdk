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
 * @bug 8397264
 * @summary Recording an exception with a very long message in the exceptions
 *          event log must not print output truncation warnings, and the
 *          record must elide the middle of the message, keep the end of a
 *          long exception class name and keep its trailer
 * @requires vm.debug
 * @modules java.base/jdk.internal.misc
 * @library /test/lib
 * @run driver LongExceptionEventLogTest
 */

import java.lang.classfile.ClassFile;
import java.lang.constant.ClassDesc;
import java.lang.constant.ConstantDescs;
import java.lang.constant.MethodTypeDesc;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;

import jdk.internal.misc.Unsafe;
import jdk.test.lib.dcmd.PidJcmdExecutor;
import jdk.test.lib.process.ProcessTools;

public class LongExceptionEventLogTest {

    public static void main(String[] args) throws Throwable {
        if (args.length > 0) {
            lookupMissingMethod();
            throwLongNamedException();
            new PidJcmdExecutor().execute("VM.events log=exc");
            return;
        }
        ProcessTools.executeTestJava("--add-exports=java.base/jdk.internal.misc=ALL-UNNAMED",
                                     "-XX:+UnlockDiagnosticVMOptions",
                                     "-XX:LogEventsBufferEntries=1000",
                                     "-Dtest.jdk=" + System.getProperty("test.jdk"),
                                     LongExceptionEventLogTest.class.getName(), "child")
                .outputTo(System.out)
                .errorTo(System.out)
                .shouldHaveExitValue(0)
                .shouldNotContain("output truncated")
                .shouldMatch("hashCode\\(HeadC+ \\.\\.\\. \\([0-9]+ characters omitted\\) \\.\\.\\. C+Tail\\)'> \\(0x[0-9a-f]+\\) \\s*thrown \\[[^\\]]*, line [0-9]+\\]")
                .shouldMatch("Exception <a '\\.\\.\\.E+Tail'\\{0x[0-9a-f]+\\}> \\(0x[0-9a-f]+\\) \\s*thrown \\[[^\\]]*, line [0-9]+\\]");
    }

    private static void lookupMissingMethod() throws Throwable {
        ClassDesc longName = ClassDesc.of("Head" + "C".repeat(3000) + "Tail");
        byte[] bytes = ClassFile.of().build(longName, cb -> cb
                .withSuperclass(ConstantDescs.CD_Object)
                .withMethodBody("m", MethodTypeDesc.of(ConstantDescs.CD_long, longName),
                                ClassFile.ACC_STATIC, code -> code.lconst_0().lreturn()));
        Class<?> longNamed = MethodHandles.lookup().defineClass(bytes);
        try {
            MethodHandles.lookup().findStatic(LongExceptionEventLogTest.class, "hashCode",
                                              MethodType.methodType(long.class, longNamed));
            throw new RuntimeException("Expected NoSuchMethodException");
        } catch (NoSuchMethodException expected) {
        }
    }

    private static void throwLongNamedException() throws Throwable {
        ClassDesc longName = ClassDesc.of("Head" + "E".repeat(3000) + "Tail");
        ClassDesc superDesc = ClassDesc.of("java.lang.RuntimeException");
        byte[] bytes = ClassFile.of().build(longName, cb -> cb
                .withSuperclass(superDesc)
                .withMethodBody(ConstantDescs.INIT_NAME, ConstantDescs.MTD_void,
                                ClassFile.ACC_PUBLIC, code -> code
                                        .aload(0)
                                        .invokespecial(superDesc, ConstantDescs.INIT_NAME, ConstantDescs.MTD_void)
                                        .return_()));
        Class<?> longNamed = MethodHandles.lookup().defineClass(bytes);
        Throwable exception = (Throwable) longNamed.getConstructor().newInstance();
        try {
            Unsafe.getUnsafe().throwException(exception);
            throw new RuntimeException("Expected " + exception);
        } catch (RuntimeException expected) {
            if (expected != exception) {
                throw expected;
            }
        }
    }
}
