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
import java.io.IOException;
import java.security.KeyStore;
import java.util.Base64;
import java.util.stream.Stream;

import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.Arguments;
import org.junit.jupiter.params.provider.MethodSource;

import static org.junit.jupiter.api.Assertions.assertThrows;

public class PKCS12AttrValueIAETest {

    private static final String INVALID_BOOLEAN =
            "MEMCAQMwPgYJKoZIhvcNAQcBoDEELzAtMCsGCSqGSIb3DQEHAaAe"
            + "BBwwGjAYBgMqAwSgAgUAMQ0wCwYDKgMFMQQBAv//";

    private static final String INVALID_UTC_TIME =
            "MEcCAQMwQgYJKoZIhvcNAQcBoDUEMzAxMC8GCSqGSIb3DQEHAaAi"
            + "BCAwHjAcBgMqAwSgAgUAMREwDwYDKgMFMQgXBjk5MDEwMQ==";

    static Stream<Arguments> malformedAttributes() {
        return Stream.of(
                Arguments.of("BOOLEAN", INVALID_BOOLEAN, null),
                Arguments.of("BOOLEAN", INVALID_BOOLEAN, "test"),
                Arguments.of("UTCTime", INVALID_UTC_TIME, null),
                Arguments.of("UTCTime", INVALID_UTC_TIME, "test")
        );
    }

    @ParameterizedTest(name = "{0}, password={2}")
    @MethodSource("malformedAttributes")
    void testMalformedAttribute(String type, String encoded,
                                String password) throws Exception {
        byte[] p12 = Base64.getDecoder().decode(encoded);
        char[] pw = password == null ? null : password.toCharArray();

        KeyStore ks = KeyStore.getInstance("PKCS12");

        assertThrows(IOException.class,
                () -> ks.load(new ByteArrayInputStream(p12), pw));
    }
}