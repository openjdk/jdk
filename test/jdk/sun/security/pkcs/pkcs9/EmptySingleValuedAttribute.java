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
 * You should have received a copy of the GNU General Public License
 * version 2 along with this work; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 * or visit www.oracle.com if you need additional information or have any
 * questions.
 */

/**
 * @test
 * @bug 8400442
 * @summary Reject an empty value SET for a single-valued PKCS9 attribute
 * @modules java.base/sun.security.pkcs
 *          java.base/sun.security.util
 * @run junit ${test.main.class}
 */

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.security.cert.CertificateException;
import java.security.cert.CertificateFactory;
import java.util.HexFormat;

import sun.security.pkcs.PKCS9Attribute;
import sun.security.util.DerValue;

import org.junit.jupiter.api.Test;

import static org.junit.jupiter.api.Assertions.assertThrows;

public class EmptySingleValuedAttribute {

    @Test
    public void testEmptySingleValuedAttribute() {
        // contentType is single-valued, but its SET is empty.
        byte[] attribute = HexFormat.of().parseHex(
                "300d06092a864886f70d0109033100");

        assertThrows(IOException.class, () -> {
            new PKCS9Attribute(new DerValue(attribute));
        });
    }

    @Test
    public void testMalformedPKCS7() throws Exception {
        // SignedData containing a contentType attribute with an empty SET.
        byte[] encoded = HexFormat.of().parseHex(
                "305f06092a864886f70d010702a05230500201013100300b06092a864886f70d01"
              + "0701313c303a02010130053000020101300b0609608648016503040201a00f300d"
              + "06092a864886f70d0109033100300b06092a864886f70d0101010403010203");

        CertificateFactory factory =
                CertificateFactory.getInstance("X.509");

        assertThrows(CertificateException.class, () -> {
            factory.generateCertPath(
                    new ByteArrayInputStream(encoded), "PKCS7");
        });
    }
}
