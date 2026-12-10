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
 * @bug 8399749
 * @summary JceKeyStore.engineLoad() throws unchecked exceptions on malformed input
 * @run junit ${test.main.class}
 */

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.security.KeyStore;
import java.security.NoSuchAlgorithmException;
import java.security.cert.CertificateException;
import java.util.Base64;

import org.junit.jupiter.api.Test;

import static org.junit.jupiter.api.Assertions.fail;

public class JceKeyStoreLoadUncheckedTest {

    private static final char[] PASSWORD = "changeit".toCharArray();
    private static final char[] WRONG_PASSWORD = "wrong-password".toCharArray();

    private static final byte[] NUM_CERTS_NEGATIVE_KS = Base64.getDecoder().decode(
            "zs7OzgAAAAIAAAABAAAAAQABYQAAAAAAAAAAAAAABAAAAAD/////");
    private static final byte[] SEALED_KEY_TC_STRING_KS = Base64.getDecoder().decode(
            "zs7OzgAAAAIAAAABAAAAAwABYQAAAAAAAAAArO0ABXQABWhlbGxv");
    private static final byte[] JKS_NUM_CERTS_NEGATIVE_KS = Base64.getDecoder().decode(
            "/u3+/gAAAAIAAAABAAAAAQABYQAAAAAAAAAAAAAABAAAAAD/////");

    @Test
    void negativeNumOfCertsThrowsCheckedExceptionOnly() throws Exception {
        KeyStore keyStore = KeyStore.getInstance("JCEKS");
        try {
            keyStore.load(new ByteArrayInputStream(NUM_CERTS_NEGATIVE_KS), PASSWORD);
            fail("Malformed JCEKS keystore with negative numOfCerts was accepted");
        } catch (IOException | NoSuchAlgorithmException | CertificateException expected) {
        }
    }

    @Test
    void serializedStringSealedKeyThrowsCheckedExceptionOnly() throws Exception {
        KeyStore keyStore = KeyStore.getInstance("JCEKS");
        try {
            keyStore.load(new ByteArrayInputStream(SEALED_KEY_TC_STRING_KS), PASSWORD);
            fail("JCEKS keystore with serialized string instead of SealedObject was accepted");
        } catch (IOException | NoSuchAlgorithmException | CertificateException expected) {
        }
    }

    @Test
    void rejectedRegardlessOfPassword() throws Exception {
        for (byte[] keystoreBytes : new byte[][] { NUM_CERTS_NEGATIVE_KS, SEALED_KEY_TC_STRING_KS }) {
            KeyStore keyStore = KeyStore.getInstance("JCEKS");
            try {
                keyStore.load(new ByteArrayInputStream(keystoreBytes), WRONG_PASSWORD);
                fail("Malformed JCEKS keystore was accepted with wrong password");
            } catch (IOException | NoSuchAlgorithmException | CertificateException expected) {
            }
        }
    }

    @Test
    void jksRejectsSameStructureWithCheckedException() throws Exception {
        KeyStore keyStore = KeyStore.getInstance("JKS");
        try {
            keyStore.load(new ByteArrayInputStream(JKS_NUM_CERTS_NEGATIVE_KS), PASSWORD);
            fail("Malformed JKS keystore was accepted");
        } catch (IOException | NoSuchAlgorithmException | CertificateException expected) {
        }
    }
}