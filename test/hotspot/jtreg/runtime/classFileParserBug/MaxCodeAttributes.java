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
 * @summary Adding max repeatable code attributes
 * @bug 8400394
 * @requires vm.gc != "Epsilon"
 * @run main MaxCodeAttributes
 */

import java.lang.classfile.Attribute;
import java.lang.classfile.AttributeMapper;
import java.lang.classfile.AttributedElement;
import java.lang.classfile.BufWriter;
import java.lang.classfile.ClassFile;
import java.lang.classfile.ClassReader;
import java.lang.classfile.CustomAttribute;

import java.lang.classfile.attribute.LineNumberTableAttribute;
import java.lang.classfile.attribute.LocalVariableTableAttribute;
import java.lang.classfile.attribute.LocalVariableTypeTableAttribute;
import static java.lang.classfile.ClassFile.ACC_PUBLIC;
import static java.lang.classfile.ClassFile.ACC_STATIC;
import static java.lang.classfile.ClassFile.ACC_SUPER;
import static java.lang.constant.ConstantDescs.CD_void;
import java.lang.constant.ClassDesc;
import java.lang.constant.MethodTypeDesc;

import java.lang.invoke.MethodHandles;

import java.util.List;

public class MaxCodeAttributes {

    static final int MAX_CODE_ATTRIBUTES = (1 << 16) - 1; // Code attributes length defined as "u2"

    // Wrap empty attribute types to be added to code attributes...
    private static final class CodeAttribute extends CustomAttribute<CodeAttribute> {
        <A extends Attribute<A>> CodeAttribute(A codeAttribute) {
            super(new AttributeMapper<CodeAttribute>() {
                    @Override
                    public String name() {
                        return codeAttribute.attributeMapper().name();
                    }

                    @Override
                    public boolean allowMultiple() {
                        return true;
                    }

                    @Override
                    public AttributeStability stability() {
                        return codeAttribute.attributeMapper().stability();
                    }

                    @Override
                    public CodeAttribute readAttribute(AttributedElement enclosing, ClassReader reader, int offset) {
                        throw new UnsupportedOperationException("Should not reach here: write only");
                    }

                    @Override
                    public void writeAttribute(BufWriter writer, CodeAttribute ignored) {
                        codeAttribute.attributeMapper().writeAttribute(writer, codeAttribute);
                    }
                });
        }
    }

    // Generate class file byte, defining a single simple method, the given nof of repeated attributes to be added to the code...
    static byte[] generateSingleMethodWithAttributes(String className, int nofAttributes, CodeAttribute codeAttribute) {
        return ClassFile.of().build(ClassDesc.of(className), builder -> builder
                                    .withVersion(ClassFile.JAVA_8_VERSION, 0)
                                    .withFlags(ACC_PUBLIC | ACC_SUPER)
                                    .withMethodBody("singleMethodWith" + nofAttributes + "CodeAttributes",
                                                    MethodTypeDesc.of(CD_void), ACC_PUBLIC | ACC_STATIC,
                                                    code -> {
                                                        code.return_();
                                                        for (int i = 0; i < nofAttributes; ++i) {
                                                            code.with(codeAttribute);
                                                        }
                                                    }));

    }

    // Attempt to define a test class
    static void testDefineClass(CodeAttribute codeAttribute) throws Throwable {
        String className = "TestSingleMethodWithAttributes_" + codeAttribute.attributeMapper().name();
        MethodHandles.lookup().defineClass(generateSingleMethodWithAttributes(className, MAX_CODE_ATTRIBUTES, codeAttribute));
    }

    public static void main(String[] args) throws Throwable {
        // Test each type of repeatable code attributes type separately up to max (max empty attributes)
        testDefineClass(new CodeAttribute(LineNumberTableAttribute.of(List.of())));
        testDefineClass(new CodeAttribute(LocalVariableTableAttribute.of(List.of())));
        testDefineClass(new CodeAttribute(LocalVariableTypeTableAttribute.of(List.of())));
        // Didn't crash, test passed
    }
}
