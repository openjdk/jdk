/*
 * Copyright (c) 2026, Loongson Technology Co. Ltd. All rights reserved.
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
 * @bug 8399447
 * @summary Verify safepoint and handshake polling on backward branches, ret/wide ret,
 *          and live operand-stack oops across GC
 * @requires test.thread.factory == null
 * @library /test/lib
 * @build jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI TestBackedgeSafepoint
 * @run main/othervm -Xint -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI TestBackedgeSafepoint
 */

import java.lang.classfile.ClassFile;
import java.lang.classfile.CodeBuilder;
import java.lang.classfile.Label;
import java.lang.classfile.Opcode;
import java.lang.classfile.instruction.DiscontinuedInstruction;
import java.lang.classfile.instruction.SwitchCase;
import java.lang.constant.ClassDesc;
import java.lang.constant.ConstantDescs;
import java.lang.constant.MethodTypeDesc;
import java.lang.reflect.Method;
import java.util.List;
import jdk.test.lib.Asserts;
import jdk.test.whitebox.WhiteBox;

public class TestBackedgeSafepoint {

    public static volatile boolean running = true;
    public static volatile long progress = 0;
    public static volatile int sink = 0;

    private static final ClassDesc CD_SELF = ClassDesc.of("TestBackedgeSafepoint");
    private static final ClassDesc CD_STR_ARR = ClassDesc.ofDescriptor("[Ljava/lang/String;");
    private static final MethodTypeDesc MTD_V = MethodTypeDesc.of(ConstantDescs.CD_void);
    private static final MethodTypeDesc MTD_NEW_ARR = MethodTypeDesc.of(CD_STR_ARR);
    private static final MethodTypeDesc MTD_STR_ARR_RET = MethodTypeDesc.of(CD_STR_ARR, CD_STR_ARR);

    public static String[] createFreshArray() {
        return new String[] {
            new String("magic-0"),
            new String("magic-1"),
            new String("magic-2"),
            new String("magic-3")
        };
    }

    public static String[] verifyAndReturn(String[] arr) {
        if (arr == null || arr.length != 4 || !"magic-0".equals(arr[0]) || !"magic-3".equals(arr[3])) {
            throw new AssertionError("Corrupted oop across backedge GC");
        }
        return arr;
    }

    private static void emitTickProgress(CodeBuilder cob) {
        cob.getstatic(CD_SELF, "progress", ConstantDescs.CD_long);
        cob.lconst_1();
        cob.ladd();
        cob.putstatic(CD_SELF, "progress", ConstantDescs.CD_long);
    }

    private static final class BytesClassLoader extends ClassLoader {
        BytesClassLoader(ClassLoader parent) {
            super(parent);
        }
        Class<?> define(String name, byte[] bytes) {
            return defineClass(name, bytes, 0, bytes.length);
        }
    }

    private static byte[] buildModernBackedgeClass() {
        return ClassFile.of().build(ClassDesc.of("GenBackedges"), cb -> {
            cb.withFlags(ClassFile.ACC_PUBLIC);

            cb.withMethodBody("loopGoto", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label exit = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.ifeq(exit);
                cob.goto_(top);
                cob.labelBinding(exit);
                cob.return_();
            });

            cb.withMethodBody("loopGotoW", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label exit = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.ifeq(exit);
                for (int i = 0; i < 33000; i++) {
                    cob.nop();
                }
                cob.branch(Opcode.GOTO_W, top);
                cob.labelBinding(exit);
                cob.return_();
            });

            cb.withMethodBody("loopIfEq", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.iconst_1();
                cob.ixor();
                cob.ifeq(top);
                cob.return_();
            });

            cb.withMethodBody("loopIfIcmpLt", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.iconst_0();
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.if_icmplt(top);
                cob.return_();
            });

            cb.withMethodBody("loopIfAcmpEq", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label loadDiff = cob.newLabel();
                Label cmp = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.ifeq(loadDiff);
                cob.aconst_null();
                cob.aconst_null();
                cob.goto_(cmp);
                cob.labelBinding(loadDiff);
                cob.aconst_null();
                cob.ldc("stop");
                cob.labelBinding(cmp);
                cob.if_acmpeq(top);
                cob.return_();
            });

            cb.withMethodBody("loopIfNull", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label loadNonNull = cob.newLabel();
                Label cmp = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.ifeq(loadNonNull);
                cob.aconst_null();
                cob.goto_(cmp);
                cob.labelBinding(loadNonNull);
                cob.ldc("stop");
                cob.labelBinding(cmp);
                cob.ifnull(top);
                cob.return_();
            });

            cb.withMethodBody("loopIfNonNull", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label loadNull = cob.newLabel();
                Label cmp = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.ifeq(loadNull);
                cob.ldc("go");
                cob.goto_(cmp);
                cob.labelBinding(loadNull);
                cob.aconst_null();
                cob.labelBinding(cmp);
                cob.ifnonnull(top);
                cob.return_();
            });

            cb.withMethodBody("loopTableSwitch", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label exit = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.tableswitch(0, 1, exit, List.of(SwitchCase.of(0, exit), SwitchCase.of(1, top)));
                cob.labelBinding(exit);
                cob.return_();
            });

            cb.withMethodBody("loopLookupSwitch", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label exit = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.lookupswitch(exit, List.of(SwitchCase.of(1, top), SwitchCase.of(42, exit)));
                cob.labelBinding(exit);
                cob.return_();
            });

            cb.withMethodBody("loopStackOopPure", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                cob.invokestatic(CD_SELF, "createFreshArray", MTD_NEW_ARR);
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.ifne(top);
                cob.invokestatic(CD_SELF, "verifyAndReturn", MTD_STR_ARR_RET);
                cob.pop();
                cob.return_();
            });

            cb.withMethodBody("loopStackOopInvokeTarget", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label exit = cob.newLabel();
                cob.invokestatic(CD_SELF, "createFreshArray", MTD_NEW_ARR);
                cob.labelBinding(top);
                cob.invokestatic(CD_SELF, "verifyAndReturn", MTD_STR_ARR_RET);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.ifeq(exit);
                cob.goto_(top);
                cob.labelBinding(exit);
                cob.invokestatic(CD_SELF, "verifyAndReturn", MTD_STR_ARR_RET);
                cob.pop();
                cob.return_();
            });
        });
    }

    private static byte[] buildLegacyRetClass() {
        return ClassFile.of(ClassFile.StackMapsOption.DROP_STACK_MAPS).build(ClassDesc.of("GenLegacyRet"), cb -> {
            cb.withVersion(ClassFile.JAVA_5_VERSION, 0);
            cb.withFlags(ClassFile.ACC_PUBLIC);

            cb.withMethodBody("loopRet", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label sub = cob.newLabel();
                Label exit = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.ifeq(exit);
                cob.with(DiscontinuedInstruction.JsrInstruction.of(sub));
                cob.goto_(top);
                cob.labelBinding(sub);
                cob.astore(1);
                cob.with(DiscontinuedInstruction.RetInstruction.of(Opcode.RET, 1));
                cob.labelBinding(exit);
                cob.return_();
            });

            cb.withMethodBody("loopWideRet", MTD_V, ClassFile.ACC_PUBLIC | ClassFile.ACC_STATIC, cob -> {
                Label top = cob.newLabel();
                Label sub = cob.newLabel();
                Label exit = cob.newLabel();
                cob.labelBinding(top);
                emitTickProgress(cob);
                cob.getstatic(CD_SELF, "running", ConstantDescs.CD_boolean);
                cob.ifeq(exit);
                cob.with(DiscontinuedInstruction.JsrInstruction.of(sub));
                cob.goto_(top);
                cob.labelBinding(sub);
                cob.astore(260);
                cob.with(DiscontinuedInstruction.RetInstruction.of(Opcode.RET_W, 260));
                cob.labelBinding(exit);
                cob.return_();
            });
        });
    }

    private static void runCase(WhiteBox wb, String label, boolean exerciseGC, Runnable loopBody) throws Exception {
        running = true;
        progress = 0;
        Throwable[] workerErr = new Throwable[1];

        Thread worker = new Thread(() -> {
            try {
                loopBody.run();
            } catch (Throwable t) {
                workerErr[0] = t;
            }
        }, "backedge-worker-" + label);
        worker.setDaemon(true);
        worker.start();

        try {
            while (progress < 10) {
                if (!worker.isAlive()) {
                    throw new RuntimeException("Worker exited early in " + label, workerErr[0]);
                }
                Thread.onSpinWait();
            }

            for (int i = 0; i < 3; i++) {
                int walked = wb.handshakeWalkStack(worker, false);
                Asserts.assertEQ(walked, 1, "Must walk worker stack in " + label);
            }
            if (exerciseGC) {
                for (int i = 0; i < 3; i++) {
                    byte[][] garbage = new byte[64][4096];
                    sink += garbage.length;
                    wb.fullGC();
                }
            }
        } finally {
            running = false;
            worker.join();
        }

        if (workerErr[0] != null) {
            throw new RuntimeException("Worker failed in " + label, workerErr[0]);
        }
        System.out.println("PASS: " + label);
    }

    public static void main(String[] args) throws Exception {
        WhiteBox wb = WhiteBox.getWhiteBox();
        BytesClassLoader cl = new BytesClassLoader(TestBackedgeSafepoint.class.getClassLoader());
        Class<?> modern = cl.define("GenBackedges", buildModernBackedgeClass());
        Class<?> legacy = cl.define("GenLegacyRet", buildLegacyRetClass());

        String[] branchCases = {
            "loopGoto", "loopGotoW", "loopIfEq", "loopIfIcmpLt",
            "loopIfAcmpEq", "loopIfNull", "loopIfNonNull",
            "loopTableSwitch", "loopLookupSwitch"
        };
        for (String name : branchCases) {
            Method m = modern.getMethod(name);
            runCase(wb, name, false, () -> {
                try {
                    m.invoke(null);
                } catch (Exception e) {
                    throw new RuntimeException(e);
                }
            });
        }

        for (String name : new String[] { "loopStackOopPure", "loopStackOopInvokeTarget" }) {
            Method m = modern.getMethod(name);
            runCase(wb, name, true, () -> {
                try {
                    m.invoke(null);
                } catch (Exception e) {
                    throw new RuntimeException(e);
                }
            });
        }

        for (String name : new String[] { "loopRet", "loopWideRet" }) {
            Method m = legacy.getMethod(name);
            runCase(wb, name, true, () -> {
                try {
                    m.invoke(null);
                } catch (Exception e) {
                    throw new RuntimeException(e);
                }
            });
        }
    }
}
