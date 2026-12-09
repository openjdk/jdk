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
 * @bug 8399071
 * @summary Verify that malformed PKCS12 bag attributes cause IOException
 * @run junit ${test.main.class}
 */

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.security.KeyStore;
import java.security.PKCS12Attribute;
import java.util.Arrays;
import java.util.Set;
import java.util.stream.Stream;

import javax.crypto.spec.SecretKeySpec;

import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.Arguments;
import org.junit.jupiter.params.provider.MethodSource;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertInstanceOf;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class PKCS12AttrValueIAETest {

    private static final String ATTRIBUTE_OID = "1.2.3.4";

    static Stream<Arguments> malformedAttributes() {
        return Stream.of(
                Arguments.of("BOOLEAN", 0x01, null),
                Arguments.of("BOOLEAN", 0x01, "test"),
                Arguments.of("UTCTime", 0x17, null),
                Arguments.of("UTCTime", 0x17, "test")
        );
    }

    private static byte[] createMalformedP12(int invalidTag) throws Exception {
        KeyStore ks = KeyStore.getInstance("PKCS12");
        ks.load(null, null);

        PKCS12Attribute attribute = new PKCS12Attribute(ATTRIBUTE_OID, "01:02");
        KeyStore.SecretKeyEntry entry = new KeyStore.SecretKeyEntry(
                new SecretKeySpec(new byte[16], "AES"), Set.of(attribute));
        ks.setEntry("test", entry,
                new KeyStore.PasswordProtection("test".toCharArray()));

        ByteArrayOutputStream out = new ByteArrayOutputStream();
        ks.store(out, null); // No MacData, so the modified encoding is accepted for parsing.
        byte[] p12 = out.toByteArray();

        byte[] encoded = attribute.getEncoded();
        int valueOffset = encoded.length - 4;
        assertArrayEquals(new byte[]{0x04, 0x02, 0x01, 0x02},
                Arrays.copyOfRange(encoded, valueOffset, encoded.length));

        int offset = findAttribute(p12, encoded);
        p12[offset + valueOffset] = (byte) invalidTag;
        return p12;
    }

    private static int findAttribute(byte[] data, byte[] encoded) {
        int offset = -1;
        for (int i = 0; i <= data.length - encoded.length; i++) {
            if (Arrays.equals(data, i, i + encoded.length,
                    encoded, 0, encoded.length)) {
                if (offset >= 0) {
                    throw new AssertionError("Duplicate PKCS12 attribute encoding");
                }
                offset = i;
            }
        }
        if (offset < 0) {
            throw new AssertionError("PKCS12 attribute encoding not found");
        }
        return offset;
    }

    @ParameterizedTest(name = "{0}, password={2}")
    @MethodSource("malformedAttributes")
    void testMalformedAttribute(String type, int invalidTag,
                                String password) throws Exception {
        byte[] p12 = createMalformedP12(invalidTag);
        char[] pw = password == null ? null : password.toCharArray();
        KeyStore ks = KeyStore.getInstance("PKCS12");

        IOException exception = assertThrows(IOException.class,
                () -> ks.load(new ByteArrayInputStream(p12), pw));
        assertInstanceOf(IllegalArgumentException.class, exception.getCause());
    }
}
