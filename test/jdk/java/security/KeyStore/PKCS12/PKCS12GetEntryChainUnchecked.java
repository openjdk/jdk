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
 * @bug 8400395
 * @summary KeyStore.getEntry() must not throw unchecked exceptions for malformed PKCS12 entries
 * @run junit ${test.main.class}
 */

import java.io.ByteArrayInputStream;
import java.io.InputStream;
import java.security.KeyStore;
import java.security.KeyStoreException;
import java.security.NoSuchAlgorithmException;
import java.security.UnrecoverableEntryException;
import java.util.Base64;

import org.junit.jupiter.api.Test;

import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.junit.jupiter.api.Assertions.fail;

public class PKCS12GetEntryChainUnchecked {

    private static final char[] PASSWORD = "changeit".toCharArray();
    private static final String ALIAS = "victim";

    private static final String KEY_NO_CERT_B64 =
            "MIIBTAIBAzCCAUUGCSqGSIb3DQEHAaCCATYEggEyMIIBLjCCASoGCSqGSIb3" +
            "DQEHAaCCARsEggEXMIIBEzCCAQ8GCyqGSIb3DQEMCgECoIG9MIG6MGYGCSqG" +
            "SIb3DQEFDTBZMDgGCSqGSIb3DQEFDDArBBT3Qaylk9jp03akqoxodzY4+a+M" +
            "nAICJxACASAwDAYIKoZIhvcNAgkFADAdBglghkgBZQMEASoEEAqevLBemMoN" +
            "J8duxFpabk4EUBQKMrVSRjzMngB5YTKT4uqDu92LZ5kvz/81fuiGYC8eiiMv" +
            "hp7g9ZQdUkpXu+oBHbAD//YV+CN7mVBh3UJeFMM6PMS688X2vpe3Vz5aIWzg" +
            "MUAwGwYJKoZIhvcNAQkUMQ4eDAB2AGkAYwB0AGkAbTAhBgkqhkiG9w0BCRUx" +
            "FAQSVGltZSAxNzk2NjU1NjMwNzUx";

    private static final String KEY_MISMATCHED_CERT_B64 =
            "MIIFrAIBAzCCBRoGCSqGSIb3DQEHAaCCBQsEggUHMIIFAzCCASoGCSqGSIb3" +
            "DQEHAaCCARsEggEXMIIBEzCCAQ8GCyqGSIb3DQEMCgECoIG9MIG6MGYGCSqG" +
            "SIb3DQEFDTBZMDgGCSqGSIb3DQEFDDArBBQ+rUiSBYbJpvs6V8Tkcs2HiFyG" +
            "swICJxACASAwDAYIKoZIhvcNAgkFADAdBglghkgBZQMEASoEEARFdNB/q97j" +
            "maZ1SijZEA4EUNYFvX7tAqY7gYGlK/a7iTy2FpYu6++cHc/vwQC47ZPP+pwG" +
            "i9iTQbI7/WEilYsb4u4MPC0yXfx0ai5iVBjq25lK6nwtS1SfZ3Xch4H1Z3Xe" +
            "MUAwGwYJKoZIhvcNAQkUMQ4eDAB2AGkAYwB0AGkAbTAhBgkqhkiG9w0BCRUx" +
            "FAQSVGltZSAxNzk2NjYyNTQ5Nzk3MIID0QYJKoZIhvcNAQcGoIIDwjCCA74C" +
            "AQAwggO3BgkqhkiG9w0BBwEwZgYJKoZIhvcNAQUNMFkwOAYJKoZIhvcNAQUM" +
            "MCsEFBgNxCqJw63eGJQQYLO2s5A1w4kLAgInEAIBIDAMBggqhkiG9w0CCQUA" +
            "MB0GCWCGSAFlAwQBKgQQ37FCfoyLSZ9Vpt81NMg6P4CCA0BL9UuAESRqbIjP" +
            "jX5mlpXgF4KuId4mE0VSsHQIaS8OOiJtisSVqLiEVhL2wD8cJDJcBajL07ho" +
            "GN1zVRPMpQfjljrvwQ0zvwV7iOKyUtdQp8fMnZz+HGA60gnREGg/gtQYqPuB" +
            "gW6R30wMhiHVedIDl/oPR1aDsAkNF07RT4H3fDob/zVt1zUDmg4ZDI0Rh6UV" +
            "Oawq3UrRh/Y6a7qz3ygF3t61Ui3u5y2BcOCuiE0D7JKTjhf5yIMbwntKKx5J" +
            "32KJcredf6tUdXQprFqhEwE58YNzXwiK8Dc8L1A8o63qCKpmjzv8/mFJSg4i" +
            "V2Tbf20i4I70BnpZdgXk5w7JFOBE8qP/lPnqCBhcT3bfnjg6IqvGSI8iadje" +
            "A3WHSojkoLkPS9Ksz877YDFqLmrbmER9l8rMEWrko/zrC2cMfESgcgeB+1Ve" +
            "6sKmFMHKUx+xc7cihaH6Wm4KDZf2dB6jsUlrw40DxUQlhinoweV/QWirREYz" +
            "ZjeB3Dwg5hfLsxGr766B8TcynwPqP2QZKZ61tK+I+7qgLS7OJbAERp2fKTYs" +
            "NKAVrm5dTorXab4ryNiK1kJbK31QoipbjLp0R5hq/TQuoHyY3qZL7+f147AQ" +
            "sJDniSy36nu7ItUaJ6M9eaZjafvARRYds2ri2qka4Q4ZjcSScXZ4UBXyMbNv" +
            "OChfVghph+7v1zpYyzKCGeVjviF/OSYuuc+UWyzA1rY4XwfvPt/Q7N8mLQ8z" +
            "R7AAX2wHG+uOkQPNYuNsO9n4DgtCgIGFtpjv/2rRsKE0B5cgF23z+gODVfM5" +
            "Xf8znT0aGkT4VS1OILaSET3PzebYrQEj4vt5UeoRMAS/PuJATJ4rt1zFqMcZ" +
            "U4Ncd18v4R83U4Yyd8XICo74RjFkm2jWUBMzz0DK3wrdqd1oRFaSDv0Kkbvs" +
            "t7obg8gu7n8FQIqnOaC1Fj834wy/xfQO3PaLYMTVZSx4Po2pzbLP8NjFeu/l" +
            "c1Mh1hmLZrYU8iXDzxneFnYNgz7aw6Lomel/zj2ZxKItgMymqXFl5Myn1CxJ" +
            "tb+W3acM3QeSR/5pdmPxkU4kGzVnpSt2rdt/nDGWA1/IS1avwdn19g2dCS5U" +
            "BM23+26T1wLY4/TVMIGIMHkwVQYJKoZIhvcNAQUOMEgwOAYJKoZIhvcNAQUM" +
            "MCsEFLH5C/tgyGyN4MIXIQBfSDv1aYuAAgInEAIBIDAMBggqhkiG9w0CCQUA" +
            "MAwGCCqGSIb3DQIJBQAEICzOKbH3zMd8ipkZmWr/ovVqvaw1kjd1FTHdwSM5" +
            "9t4xBAhOT1QgVVNFRAIBAQ==";

    @Test
    public void testPrivateKeyWithoutCertificateChain() {
        byte[] p12 = Base64.getDecoder().decode(KEY_NO_CERT_B64);

        loadAndVerifyGetEntry(p12, ALIAS);
    }

    @Test
    public void testPrivateKeyWithMismatchedCertificate() {
        byte[] p12 = Base64.getDecoder().decode(KEY_MISMATCHED_CERT_B64);

        loadAndVerifyGetEntry(p12, ALIAS);
    }

    private static void loadAndVerifyGetEntry(byte[] p12, String alias) {
        KeyStore ks;
        try {
            ks = KeyStore.getInstance("PKCS12");
            try (InputStream in = new ByteArrayInputStream(p12)) {
                ks.load(in, PASSWORD);
            }
        } catch (Exception e) {
            fail("load() failed: " + e.getClass().getName()
                    + ": " + e.getMessage(), e);
            return;
        }

        try {
            KeyStore.Entry entry =
                    ks.getEntry(alias, new KeyStore.PasswordProtection(PASSWORD));
            assertNotNull(entry);
            assertTrue(entry instanceof KeyStore.PrivateKeyEntry,
                    "expected PrivateKeyEntry, got " + entry.getClass());
        } catch (KeyStoreException | NoSuchAlgorithmException |
                 UnrecoverableEntryException e) {
        }
    }
}
