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
 * @bug 8397700
 * @summary Methods of an interface can be called often enough to get compiled
 *          before the interface is initialized.
 * @requires vm.flagless
 * @requires vm.compiler1.enabled | vm.compiler2.enabled
 * @library /test/lib
 * @run driver compiler.runtime.TestMethodsOfUninitializedInterface
 */

package compiler.runtime;

import java.lang.classfile.ClassFile;
import java.lang.constant.ClassDesc;
import java.lang.constant.MethodTypeDesc;
import java.lang.invoke.MethodHandles;
import java.util.function.IntSupplier;

import jdk.test.lib.process.OutputAnalyzer;
import jdk.test.lib.process.ProcessTools;

import static java.lang.constant.ConstantDescs.CD_Object;
import static java.lang.constant.ConstantDescs.CD_int;
import static java.lang.constant.ConstantDescs.INIT_NAME;
import static java.lang.constant.ConstantDescs.MTD_void;

public class TestMethodsOfUninitializedInterface {
    static final int ITERATIONS = 20_000;
    static final String PARENT_DONE = "Parent initializer done";

    static boolean initialized;

    static boolean markInitialized() {
        initialized = true;
        return true;
    }

    interface WithDefault {
        boolean INITIALIZED = markInitialized();

        default int next(int i) {
            return i + 1;
        }
    }

    // The initializer of Parent runs before WithDefault is initialized.
    static class Parent {
        static {
            Child child = new Child();
            callNext(child);
            if (initialized) {
                throw new RuntimeException("WithDefault is initialized");
            }
            System.out.println(PARENT_DONE);
        }
    }

    static class Child extends Parent implements WithDefault {
    }

    static void callNext(WithDefault w) {
        int sum = 0;
        for (int i = 0; i < ITERATIONS; i++) {
            sum += w.next(i) - i;
        }
        if (sum != ITERATIONS) {
            throw new RuntimeException("Wrong sum: " + sum);
        }
    }

    interface Left {
        default int get() {
            return 1;
        }
    }

    interface Right {
        default int get() {
            return 2;
        }
    }

    // Both inherits two defaults for get(). The VM adds a method to Both that throws
    // IncompatibleClassChangeError, and nothing initializes Both.
    // javac rejects these two, so their class files are generated:
    //
    // interface Both extends Left, Right {
    // }
    //
    // class Caller implements Both, IntSupplier {
    //     public int getAsInt() {
    //         return Both.super.get();
    //     }
    // }
    static IntSupplier newCaller() throws ReflectiveOperationException {
        String prefix = TestMethodsOfUninitializedInterface.class.getName();
        ClassDesc both = ClassDesc.of(prefix + "Both");
        ClassDesc caller = ClassDesc.of(prefix + "Caller");
        MethodTypeDesc intNoArgs = MethodTypeDesc.of(CD_int);
        MethodHandles.Lookup lookup = MethodHandles.lookup();

        lookup.defineClass(ClassFile.of().build(both, clb -> clb
                .withFlags(ClassFile.ACC_INTERFACE | ClassFile.ACC_ABSTRACT)
                .withInterfaceSymbols(Left.class.describeConstable().orElseThrow(),
                                      Right.class.describeConstable().orElseThrow())));

        Class<?> callerClass = lookup.defineClass(ClassFile.of().build(caller, clb -> clb
                .withInterfaceSymbols(both, IntSupplier.class.describeConstable().orElseThrow())
                .withMethodBody(INIT_NAME, MTD_void, ClassFile.ACC_PUBLIC, cob -> cob
                        .aload(0)
                        .invokespecial(CD_Object, INIT_NAME, MTD_void)
                        .return_())
                .withMethodBody("getAsInt", intNoArgs, ClassFile.ACC_PUBLIC, cob -> cob
                        .aload(0)
                        .invokespecial(both, "get", intNoArgs, true)
                        .ireturn())));

        return (IntSupplier) callerClass.getDeclaredConstructor().newInstance();
    }

    static void runTest() throws Exception {
        Child child = new Child();
        if (!initialized) {
            throw new RuntimeException("WithDefault is not initialized");
        }
        callNext(child);

        IntSupplier caller = newCaller();
        for (int i = 0; i < ITERATIONS; i++) {
            try {
                caller.getAsInt();
                throw new RuntimeException("No IncompatibleClassChangeError");
            } catch (IncompatibleClassChangeError e) {
                if (e.getClass() != IncompatibleClassChangeError.class) {
                    throw e;
                }
            }
        }
    }

    public static void main(String[] args) throws Exception {
        if (args.length > 0) {
            runTest();
            return;
        }
        String name = TestMethodsOfUninitializedInterface.class.getName();
        OutputAnalyzer output = ProcessTools.executeTestJava(
                "-Xbatch", "-XX:+PrintCompilation",
                "-XX:CompileCommand=dontinline,*WithDefault::next",
                "-XX:CompileCommand=dontinline,*Both::get",
                name, "run");
        output.shouldHaveExitValue(0);
        // next() has to be compiled before WithDefault is initialized.
        String stdout = output.getStdout();
        int nextCompiled = stdout.indexOf(name + "$WithDefault::next");
        if (nextCompiled < 0 || nextCompiled > stdout.indexOf(PARENT_DONE)) {
            throw new RuntimeException("next() is not compiled in time");
        }
        output.shouldContain(name + "Both::get");
    }
}
