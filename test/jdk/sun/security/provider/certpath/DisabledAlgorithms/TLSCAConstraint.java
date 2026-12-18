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

import static jdk.test.lib.Asserts.assertEquals;
import static jdk.test.lib.Asserts.assertThrows;
import static jdk.test.lib.Asserts.assertTrue;
import static jdk.test.lib.security.CertificateBuilder.KeyUsage.DIGITAL_SIGNATURE;
import static jdk.test.lib.security.CertificateBuilder.KeyUsage.KEY_CERT_SIGN;

import java.security.KeyPair;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.Security;
import java.security.cert.CertPathValidatorException;
import java.security.cert.CertPathValidatorException.BasicReason;
import java.security.cert.X509Certificate;
import java.security.spec.ECGenParameterSpec;
import java.util.ArrayList;
import java.util.List;
import javax.net.ssl.ExtendedSSLSession;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLHandshakeException;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLSocket;
import jdk.test.lib.security.CertificateBuilder;
import jdk.test.lib.security.SSLContextBuilder;
import sun.security.validator.ValidatorException;

/*
 * @test
 * @bug 8399102
 * @summary Check the CA constraint and named group selection in TLS
 * @library /test/lib
 *          /javax/net/ssl/templates
 * @modules java.base/sun.security.util
 *          java.base/sun.security.validator
 *          java.base/sun.security.x509
 *
 * @run main/othervm TLSCAConstraint secp256r1 CA
 * @run main/othervm TLSCAConstraint EC CA
 * @run main/othervm TLSCAConstraint EC CA & usage SignedJAR
 * @run main/othervm TLSCAConstraint EC keySize == 256 & CA
 * @run main/othervm TLSCAConstraint EC CA & keySize == 256
 * @run main/othervm TLSCAConstraint secp521r1 CA
 */

public class TLSCAConstraint extends SSLSocketTemplate {

    private static final String EC = "EC";
    private static final String RSA = "RSA";
    private static final String P256 = "secp256r1";
    private static final String P384 = "secp384r1";
    private static final String P521 = "secp521r1";
    private static final String CA_ERROR =
            "Algorithm constraints check failed on certificate CA limits. ";
    private static final String KEY_SIZE_ERROR =
            "Algorithm constraints check failed on keysize limits: "
                    + "EC 256 bit key";

    private record TestCase(
            String allowedCAKey, String curve, String expectedError) {}

    private record Certificates(X509Certificate rootCaCert,
                                X509Certificate linkCaCert,
                                X509Certificate leafCert, PrivateKey leafKey) {

        Certificates(String rootKey, String linkKey, String leafCurve)
                throws Exception {
            ArrayList<KeyPair> keys = new ArrayList<>();

            for (String name : List.of(rootKey, linkKey, leafCurve)) {
                KeyPairGenerator generator;

                if (name.equals(RSA)) {
                    generator = KeyPairGenerator.getInstance(RSA);
                    generator.initialize(2048);
                } else {
                    generator = KeyPairGenerator.getInstance(EC);
                    generator.initialize(new ECGenParameterSpec(name));
                }

                keys.add(generator.generateKeyPair());
            }

            KeyPair root = keys.getFirst();
            KeyPair link = keys.get(1);
            KeyPair leaf = keys.getLast();

            X509Certificate rootCert = CertificateBuilder.newCertificateBuilder(
                            "CN=Root CA", root.getPublic(), root.getPublic(),
                            KEY_CERT_SIGN)
                    .addBasicConstraintsExt(true, true, 1)
                    .build(null, root.getPrivate());

            X509Certificate linkCert = CertificateBuilder.newCertificateBuilder(
                            "CN=Link CA", link.getPublic(), root.getPublic(),
                            KEY_CERT_SIGN)
                    .addBasicConstraintsExt(true, true, 0)
                    .build(rootCert, root.getPrivate());

            X509Certificate leafCert = CertificateBuilder.newCertificateBuilder(
                            "CN=Leaf", leaf.getPublic(), link.getPublic(),
                            DIGITAL_SIGNATURE)
                    .build(linkCert, link.getPrivate());

            this(rootCert, linkCert, leafCert, leaf.getPrivate());
        }
    }

    private final Certificates certs;
    private final String protocol;
    private final String namedGroup;
    private final String expectedError;
    private final List<X509Certificate> trustedCerts;

    TLSCAConstraint(Certificates certs, String protocol, String namedGroup,
            String expectedError, X509Certificate... trustedCerts) {
        super(true);
        this.certs = certs;
        this.protocol = protocol;
        this.namedGroup = namedGroup;
        this.expectedError = expectedError;
        this.trustedCerts = List.of(trustedCerts);
    }

    @Override
    protected SSLContext createClientSSLContext() throws Exception {
        KeyStore trustStore = KeyStore.getInstance("PKCS12");
        trustStore.load(null, null);

        for (X509Certificate cert : trustedCerts) {
            trustStore.setCertificateEntry(
                    cert.getSubjectX500Principal().getName(), cert);
        }

        return SSLContextBuilder.builder().trustStore(trustStore)
                .tmfAlgo("PKIX").build();
    }

    @Override
    protected SSLContext createServerSSLContext() throws Exception {
        KeyStore keyStore = KeyStore.getInstance("PKCS12");
        keyStore.load(null, null);
        keyStore.setKeyEntry("server", certs.leafKey(), "pass".toCharArray(),
                new X509Certificate[]{certs.leafCert(), certs.linkCaCert()});
        return SSLContextBuilder.builder().keyStore(keyStore)
                .kmfPassphrase("pass").build();
    }

    @Override
    protected void configureClientSocket(SSLSocket socket) {
        SSLParameters params = socket.getSSLParameters();
        params.setNamedGroups(new String[]{namedGroup});
        params.setProtocols(new String[]{protocol});
        // Use an ECDHE cipher suite to test named group selection in TLS 1.2.
        params.setCipherSuites(new String[]{protocol.equals("TLSv1.3")
                ? "TLS_AES_128_GCM_SHA256"
                : "TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256"});
        socket.setSSLParameters(params);
    }

    @Override
    protected void runClientApplication(SSLSocket socket) throws Exception {
        socket.startHandshake();
        ExtendedSSLSession session = (ExtendedSSLSession) socket.getSession();

        // Check the negotiated named group and the server certificate.
        assertEquals(session.getNamedGroup(), namedGroup);
        assertEquals(session.getPeerCertificates()[0], certs.leafCert());
        super.runClientApplication(socket);
    }

    public static void main(String[] args) throws Exception {
        String policy = String.join(" ", args);
        Security.setProperty("jdk.certpath.disabledAlgorithms", policy);

        TestCase testCase = switch (policy) {
            case "secp256r1 CA" ->
                    new TestCase(P384, P256, CA_ERROR + P256);
            case "EC CA" -> new TestCase(RSA, P256, CA_ERROR + EC);
            case "EC keySize == 256 & CA" ->
                    new TestCase(P384, P256, CA_ERROR + EC);
            case "EC CA & keySize == 256" ->
                    new TestCase(P384, P256, KEY_SIZE_ERROR);
            case "secp521r1 CA" ->
                    new TestCase(P384, P521, CA_ERROR + P521);
            // SignedJAR does not apply to TLS server authentication.
            case "EC CA & usage SignedJAR" -> new TestCase(P256, P256, null);
            default -> throw new IllegalArgumentException(policy);
        };

        String curve = testCase.curve();
        Certificates allowedCerts = new Certificates(
                testCase.allowedCAKey(), testCase.allowedCAKey(), curve);
        List<TLSCAConstraint> tests = new ArrayList<TLSCAConstraint>();
        List<String> protocols = List.of("TLSv1.2", "TLSv1.3");

        // Trust the root and use the same curve for the server's public key
        // and TLS key exchange.
        for (String protocol : protocols) {
            tests.add(new TLSCAConstraint(allowedCerts, protocol, curve, null,
                    allowedCerts.rootCaCert()));
        }

        if (testCase.expectedError() != null) {
            // Test the trust anchor and the intermediate CA separately.
            Certificates root = new Certificates(
                    curve, testCase.allowedCAKey(), curve);
            Certificates link = new Certificates(
                    testCase.allowedCAKey(), curve, curve);

            for (String protocol : protocols) {
                tests.add(new TLSCAConstraint(root, protocol, curve,
                        testCase.expectedError() + ".", root.rootCaCert()));
                tests.add(new TLSCAConstraint(link, protocol, curve,
                        testCase.expectedError()
                                + " used with certificate: CN=Link CA",
                        link.rootCaCert()));
            }
        }

        if (policy.equals("secp256r1 CA")) {
            Certificates certs = new Certificates(P384, P384, P256);

            // The server certificate is the only trust anchor, so
            // "secp256r1 CA" prohibits its P-256 public key.
            tests.add(new TLSCAConstraint(certs, "TLSv1.3", curve,
                    testCase.expectedError() + ".", certs.leafCert()));

            // With the issuer as the trust anchor, the server certificate
            // is an end-entity certificate in the path.
            tests.add(new TLSCAConstraint(certs, "TLSv1.3", curve, null,
                    certs.leafCert(), certs.linkCaCert()));
        }

        for (TLSCAConstraint test : tests) {
            String expectedError = test.expectedError;

            if (expectedError == null) {
                test.run();
                continue;
            }

            SSLHandshakeException ex = assertThrows(
                    SSLHandshakeException.class, test::run);

            // Check that the client rejected the key during validation.
            String message = "PKIX path validation failed: "
                    + CertPathValidatorException.class.getName() + ": "
                    + expectedError;
            assertEquals(ex.getMessage(),
                    "(unsupported_certificate) " + message);

            Throwable cause = ex.getCause();
            assertTrue(cause instanceof ValidatorException);
            assertEquals(cause.getMessage(), message);
            assertTrue(cause.getCause() instanceof CertPathValidatorException);

            CertPathValidatorException cpve =
                    (CertPathValidatorException) cause.getCause();
            assertEquals(cpve.getReason(), BasicReason.ALGORITHM_CONSTRAINED);
            assertEquals(cpve.getMessage(), expectedError);
        }
    }
}
