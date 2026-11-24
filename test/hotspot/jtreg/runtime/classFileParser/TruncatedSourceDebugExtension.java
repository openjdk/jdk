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
 * @summary Reject truncated SourceDebugExtension before copying its contents
 * @run junit/othervm
 *      -agentlib:jdwp=transport=dt_socket,server=y,suspend=n,address=127.0.0.1:0
 *      ${test.main.class}
 */

import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.io.IOException;

import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class TruncatedSourceDebugExtension {

    private static final String CLASS_NAME = "TruncatedSde";

    private static void writeUtf8(DataOutputStream out, String value)
            throws IOException {
        out.writeByte(1);
        out.writeUTF(value);
    }

    /*
     * Construct a minimal Java 8 class file containing a single
     * SourceDebugExtension attribute.
     *
     * The attribute declares declaredLength bytes, but only
     * actualLength bytes are present in the class file.
     */
    private static byte[] createClassFile(int declaredLength, int actualLength)
            throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();

        try (DataOutputStream out = new DataOutputStream(bytes)) {
            out.writeInt(0xCAFEBABE); // Magic
            out.writeShort(0); // Minor version
            out.writeShort(52); // Major version

            // Constant pool with five entries.
            out.writeShort(6);

            writeUtf8(out, CLASS_NAME); // #1
            out.writeByte(7); // #2 CONSTANT_Class
            out.writeShort(1);

            writeUtf8(out, "java/lang/Object"); // #3
            out.writeByte(7); // #4 CONSTANT_Class
            out.writeShort(3);

            writeUtf8(out, "SourceDebugExtension"); // #5

            out.writeShort(0x0021); // ACC_PUBLIC | ACC_SUPER
            out.writeShort(2); // this_class
            out.writeShort(4); // super_class

            out.writeShort(0); // interfaces_count
            out.writeShort(0); // fields_count
            out.writeShort(0); // methods_count
            out.writeShort(1); // attributes_count

            // SourceDebugExtension attribute.
            out.writeShort(5); // attribute_name_index
            out.writeInt(declaredLength); // attribute_length

            for (int i = 0; i < actualLength; i++) {
                out.writeByte('A');
            }
        }

        return bytes.toByteArray();
    }

    private static class TestLoader extends ClassLoader {
        Class<?> define(byte[] bytes) {
            return defineClass(CLASS_NAME, bytes, 0, bytes.length);
        }
    }

    /*
     * JDWP enables the JVMTI capability needed to copy the
     * SourceDebugExtension attribute.
     *
     * A large declared length with no corresponding data exercises
     * the bounds check before the native copy. Without the fix,
     * the VM may read outside the class file buffer.
     */
    @ParameterizedTest
    @ValueSource(ints = {1 << 20, 1 << 24})
    public void testTruncatedSourceDebugExtension(int declaredLength)
            throws Exception {
        byte[] bytes = createClassFile(declaredLength, 0);

        ClassFormatError error = assertThrows(ClassFormatError.class,
                () -> new TestLoader().define(bytes));

        assertEquals("Truncated class file", error.getMessage());
    }

    /*
     * SourceDebugExtension attributes with matching declared and
     * actual lengths must remain valid, including an empty attribute.
     */
    @ParameterizedTest
    @ValueSource(ints = {0, 1, 16})
    public void testValidSourceDebugExtension(int length) throws Exception {
        byte[] bytes = createClassFile(length, length);

        Class<?> definedClass = new TestLoader().define(bytes);

        assertEquals(CLASS_NAME, definedClass.getName());
    }
}
