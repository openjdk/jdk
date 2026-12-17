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
 * @bug 8396832
 * @summary Commit signature key state only after successful validation
 * @run main FailedInitPreservesKey
 */

import java.security.InvalidKeyException;
import java.security.KeyFactory;
import java.security.KeyPair;
import java.security.KeyPairGenerator;
import java.security.Signature;
import java.security.spec.EncodedKeySpec;
import java.util.Arrays;

public class FailedInitPreservesKey {

    private static final int PRIVATE_KEY_SIZE = 2560; // ML-DSA-44 expanded key

    private static class RawEncodedKeySpec extends EncodedKeySpec {
        RawEncodedKeySpec(byte[] encoded) {
            super(encoded);
        }

        @Override
        public String getFormat() {
            return "RAW";
        }
    }

    public static void main(String[] args) throws Exception {
        var pair = KeyPairGenerator.getInstance("ML-DSA-44").generateKeyPair();
        var factory = KeyFactory.getInstance("ML-DSA-44");
        byte[] message = {1, 2, 3};

        testInitVerify(pair, factory, message);
        testInitSign(pair, factory, message);
    }

    private static void testInitVerify(KeyPair pair, KeyFactory factory,
                                       byte[] message) throws Exception {
        byte[] raw = factory.getKeySpec(pair.getPublic(),
                EncodedKeySpec.class).getEncoded();

        var signer = Signature.getInstance("ML-DSA-44");
        signer.initSign(pair.getPrivate());
        signer.update(message);
        byte[] signature = signer.sign();

        for (int length : new int[] {raw.length - 1, raw.length + 1}) {
            var verifier = Signature.getInstance("ML-DSA-44");
            verifier.initVerify(pair.getPublic());
            verifier.update(message, 0, 1);

            var bad = factory.generatePublic(new RawEncodedKeySpec(
                    Arrays.copyOf(raw, length)));
            try {
                verifier.initVerify(bad);
                throw new AssertionError("Invalid public key accepted: " + length);
            } catch (InvalidKeyException expected) { }

            verifier.update(message, 1, message.length - 1);
            if (!verifier.verify(signature)) {
                throw new AssertionError("Verification state lost: " + length);
            }
        }
    }

    private static void testInitSign(KeyPair pair, KeyFactory factory,
                                     byte[] message) throws Exception {
        for (int length : new int[] {PRIVATE_KEY_SIZE - 1, PRIVATE_KEY_SIZE + 1}) {
            var signer = Signature.getInstance("ML-DSA-44");
            signer.initSign(pair.getPrivate());
            signer.update(message, 0, 1);

            var bad = factory.generatePrivate(new RawEncodedKeySpec(
                    encodedExpandedKey(length)));
            try {
                signer.initSign(bad);
                throw new AssertionError("Invalid private key accepted: " + length);
            } catch (InvalidKeyException expected) { }

            signer.update(message, 1, message.length - 1);
            byte[] signature = signer.sign();

            var verifier = Signature.getInstance("ML-DSA-44");
            verifier.initVerify(pair.getPublic());
            verifier.update(message);
            if (!verifier.verify(signature)) {
                throw new AssertionError("Signing state lost: " + length);
            }
        }
    }

    // DER OCTET STRING encoding accepted by KeyFactory as an expanded key.
    // The payload length is deliberately incorrect for ML-DSA-44.
    private static byte[] encodedExpandedKey(int length) {
        byte[] encoded = new byte[length + 4];
        encoded[0] = 0x04;
        encoded[1] = (byte) 0x82;
        encoded[2] = (byte) (length >>> 8);
        encoded[3] = (byte) length;
        return encoded;
    }
}
