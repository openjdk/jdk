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
import static jdk.test.lib.Asserts.assertNotNull;
import static jdk.test.lib.Asserts.assertNull;
import static jdk.test.lib.Asserts.assertThrows;
import static jdk.test.lib.Asserts.assertTrue;
import static jdk.test.lib.security.CertificateBuilder.KeyUsage.DIGITAL_SIGNATURE;
import static jdk.test.lib.security.CertificateBuilder.KeyUsage.KEY_CERT_SIGN;

import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.GeneralSecurityException;
import java.security.KeyPair;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.Security;
import java.security.cert.CertPath;
import java.security.cert.CertPathBuilder;
import java.security.cert.CertPathValidator;
import java.security.cert.CertPathValidatorException;
import java.security.cert.CertPathValidatorException.BasicReason;
import java.security.cert.CertStore;
import java.security.cert.CertificateFactory;
import java.security.cert.CollectionCertStoreParameters;
import java.security.cert.PKIXBuilderParameters;
import java.security.cert.PKIXCertPathBuilderResult;
import java.security.cert.TrustAnchor;
import java.security.cert.X509CertSelector;
import java.security.cert.X509Certificate;
import java.security.spec.ECGenParameterSpec;
import java.time.Instant;
import java.util.Arrays;
import java.util.Collections;
import java.util.Date;
import java.util.Iterator;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import jdk.test.lib.security.CertificateBuilder;
import sun.security.provider.certpath.AdjacencyList;
import sun.security.provider.certpath.BuildStep;
import sun.security.provider.certpath.PKIXExtendedParameters;
import sun.security.provider.certpath.SunCertPathBuilderException;
import sun.security.validator.Validator;

/*
 * @test
 * @bug 8399102
 * @summary Check the CA constraint on trust anchors and CA certificates
 * @library /test/lib
 *          /test/jdk/sun/security/util/module_patch
 * @modules java.base/sun.security.provider.certpath
 *          java.base/sun.security.util
 *          java.base/sun.security.validator
 *          java.base/sun.security.x509
 * @build java.base/sun.security.util.FilePaths
 *
 * @run main/othervm CAConstraint signatures SHA384 CA
 * @run main/othervm CAConstraint signedJarEC EC CA & usage SignedJAR
 * @run main/othervm CAConstraint signedJarCurve secp256r1 denyAfter 2000-01-01, secp256r1 CA & usage SignedJAR
 * @run main/othervm CAConstraint usageThenCA secp256r1 usage SignedJAR & CA
 * @run main/othervm CAConstraint jdkCA secp256r1 CA & jdkCA
 * @run main/othervm CAConstraint markedCA secp256r1 CA & jdkCA
 * @run main/othervm CAConstraint checkAnchorKey secp256r1 CA, secp384r1, SHA384 CA
 */

public class CAConstraint {

    private static final String EC = "EC";
    private static final String RSA = "RSA";
    private static final String P256 = "secp256r1";
    private static final String P384 = "secp384r1";
    private static final String SHA256 = "SHA256";
    private static final String SHA384 = "SHA384";
    private static final String PROPERTY = "jdk.certpath.disabledAlgorithms";
    private static final String CA_ERROR =
            "Algorithm constraints check failed on certificate CA limits. ";
    private static final String JDK_CA_ERROR =
            "Algorithm constraints check failed on certificate anchor limits. ";
    private static final String LINK_SUBJECT = " used with certificate: CN=Link CA";
    private static final String USAGE_ERROR =
            "Usage constraint SignedJAR check failed: ";

    private static final String[][] TEST_VALUES = new String[][]{
            /*
             * Test Values Format:
             *   Scenario, root key, link key, link signature digest, expected error.
             *
             * A null link key denotes an empty certification path.
             * A null error means both validation and building must succeed.
             */

            // "SHA384 CA" applies only to the root's signature on linkCaCert.
            // The root's self-signature is outside the path, and leafCert is an
            // end-entity certificate.
            {"signatures", P384, P384, SHA256, null},
            {"signatures", P384, P384, SHA384, CA_ERROR + SHA384 + LINK_SUBJECT},

            // SignedJAR applies to both JAR signer and TSA certification paths.
            {"signedJarEC", RSA, RSA, SHA256, null},
            {"signedJarEC", P256, RSA, SHA256, USAGE_ERROR + EC + "."},
            {"signedJarEC", RSA, P256, SHA256, USAGE_ERROR + EC + LINK_SUBJECT},

            // Only the CA-qualified entry applies to the inferred curve.
            {"signedJarCurve", RSA, RSA, SHA256, null},
            {"signedJarCurve", P256, RSA, SHA256, USAGE_ERROR + P256 + "."},
            {"signedJarCurve", RSA, P256, SHA256, USAGE_ERROR + P256 + LINK_SUBJECT},

            // The last constraint in the entry reports the failure.
            {"usageThenCA", RSA, RSA, SHA256, null},
            {"usageThenCA", P256, RSA, SHA256, CA_ERROR + P256 + "."},
            {"usageThenCA", RSA, P256, SHA256, CA_ERROR + P256 + LINK_SUBJECT},

            // Only a marked trust anchor prohibits the P-256 intermediate CA.
            {"jdkCA", P384, P256, SHA256, null},
            {"markedCA", P384, P256, SHA256, JDK_CA_ERROR + P256 + LINK_SUBJECT},

            // Only CA-qualified restrictions apply to the trust anchor's
            // public key when the path is empty.
            {"checkAnchorKey", P384, null, null, null},
            {"checkAnchorKey", P256, null, null, CA_ERROR + P256 + "."}
    };

    private X509Certificate rootCaCert;
    private X509Certificate linkCaCert;
    private X509Certificate leafCert;
    private final String expectedError;
    private final boolean signedJar;
    private final boolean markedAnchor;

    private CAConstraint(String rootKey, String linkKey, String linkDigest,
            String expectedError, boolean signedJar, boolean markedAnchor)
            throws Exception {
        this.expectedError = expectedError;
        this.signedJar = signedJar;
        this.markedAnchor = markedAnchor;
        setupCertificates(rootKey, linkKey, linkDigest);
    }

    public static void main(String[] args) throws Exception {
        String scenario = args[0];
        String policy = String.join(" ",
                Arrays.copyOfRange(args, 1, args.length));
        Security.setProperty(PROPERTY, policy);

        boolean signedJar = switch (scenario) {
            case "signedJarEC", "signedJarCurve", "usageThenCA" -> true;
            case "signatures", "jdkCA", "markedCA", "checkAnchorKey" -> false;
            default -> throw new IllegalArgumentException(scenario);
        };

        for (String[] v : TEST_VALUES) {
            if (!v[0].equals(scenario)) {
                continue;
            }

            System.out.println("Running with test parameters: "
                    + Arrays.toString(v));
            new CAConstraint(v[1], v[2], v[3], v[4], signedJar,
                    scenario.equals("markedCA")).runTest();
        }
    }

    private void runTest() throws Exception {
        TrustAnchor root = new TrustAnchor(rootCaCert, null);
        TrustAnchor key = new TrustAnchor(rootCaCert.getSubjectX500Principal(),
                rootCaCert.getPublicKey(), null);

        X509CertSelector target = new X509CertSelector();

        if (linkCaCert == null) {
            target.setCertificate(rootCaCert);
            PKIXBuilderParameters params = new PKIXBuilderParameters(
                    Set.of(root), target);
            runTestInternal(List.of(), params, expectedError);

            if (expectedError == null) {
                Instant notAfter = rootCaCert.getNotAfter().toInstant();

                for (List<TrustAnchor> order : List.of(
                        List.of(root, key), List.of(key, root))) {
                    Set<TrustAnchor> ordered = Collections.unmodifiableSet(
                            new LinkedHashSet<>(order));
                    params = new PKIXBuilderParameters(ordered, target) {
                        @Override
                        public Set<TrustAnchor> getTrustAnchors() {
                            return ordered;
                        }
                    };
                    params.setDate(Date.from(notAfter.plusSeconds(1)));
                    runTestInternal(List.of(), params, null);
                }
            }

            return;
        }

        // Test each form of TrustAnchor with both the leaf and the
        // intermediate CA as the target certificate.
        for (List<X509Certificate> chain : List.of(
                List.of(leafCert, linkCaCert), List.of(linkCaCert))) {
            target.setCertificate(chain.getFirst());
            CertStore store = CertStore.getInstance("Collection",
                    new CollectionCertStoreParameters(chain));

            for (TrustAnchor anchor : List.of(root, key)) {
                PKIXBuilderParameters params = new PKIXBuilderParameters(
                        Set.of(anchor), target);
                params.addCertStore(store);

                // SignedJAR does not apply to generic validation.
                // jdkCA requires a certificate to match against cacerts.
                boolean keyOnly = anchor.getTrustedCert() == null;
                String error = signedJar || (markedAnchor && keyOnly)
                        ? null : expectedError;
                runTestInternal(chain, params, error);

                if (signedJar) {
                    for (String variant : List.of(Validator.VAR_CODE_SIGNING,
                            Validator.VAR_TSA_SERVER)) {
                        runTestInternal(chain, new PKIXExtendedParameters(
                                params, null, variant), expectedError);
                    }
                }
            }
        }
    }

    private void runTestInternal(List<X509Certificate> chain,
            PKIXBuilderParameters params, String error) throws Exception {
        params.setRevocationEnabled(false);

        // Test CertPathValidator code path.
        CertPath path = CertificateFactory.getInstance("X.509")
                .generateCertPath(chain);
        CertPathValidator validator = CertPathValidator.getInstance("PKIX");

        if (error == null) {
            validator.validate(path, params);
        } else {
            CertPathValidatorException ex = assertThrows(
                    CertPathValidatorException.class,
                    () -> validator.validate(path, params));
            assertEquals(ex.getReason(), BasicReason.ALGORITHM_CONSTRAINED);
            assertEquals(ex.getMessage(), error);

            if (chain.isEmpty()) {
                // For an empty path, the exception has no certificate index
                // or cause.
                assertEquals(ex.getIndex(), -1);
                assertNull(ex.getCause());
            } else {
                Throwable cause = ex.getCause();
                assertTrue(cause instanceof CertPathValidatorException);
                CertPathValidatorException cpve =
                        (CertPathValidatorException) cause;
                assertEquals(cpve.getReason(),
                        BasicReason.ALGORITHM_CONSTRAINED);
                assertEquals(cpve.getMessage(), error);
            }
        }

        // Test CertPathBuilder code path.
        CertPathBuilder builder = CertPathBuilder.getInstance("PKIX");

        if (error == null) {
            PKIXCertPathBuilderResult result =
                    (PKIXCertPathBuilderResult) builder.build(params);
            assertEquals(result.getCertPath().getCertificates(), chain);

            if (chain.isEmpty()) {
                // Both orders must select the root certificate as the
                // trust anchor and produce an empty path.
                assertEquals(result.getTrustAnchor().getTrustedCert(),
                        rootCaCert);
            }
        } else {
            SunCertPathBuilderException ex = assertThrows(
                    SunCertPathBuilderException.class,
                    () -> builder.build(params));
            assertEquals(ex.getMessage(), "unable to find valid certification "
                    + "path to requested target");

            // Look up the candidate's failure in the builder's adjacency list.
            AdjacencyList adjacency = ex.getAdjacencyList();
            assertNotNull(adjacency);
            Iterator<BuildStep> steps = adjacency.iterator();

            while (steps.hasNext()) {
                if (steps.next().getThrowable()
                        instanceof CertPathValidatorException cause) {
                    assertEquals(cause.getReason(),
                            BasicReason.ALGORITHM_CONSTRAINED);
                    assertEquals(cause.getMessage(), error);
                    return;
                }
            }

            throw new AssertionError("Missing CertPathValidatorException", ex);
        }
    }

    private void setupCertificates(String rootKey, String linkKey,
            String linkDigest) throws Exception {
        KeyPair root = generateKeyPair(rootKey);
        String rootSignature = rootKey.equals(RSA) ? "withRSA" : "withECDSA";

        rootCaCert = CertificateBuilder.newCertificateBuilder("CN=Root CA",
                        root.getPublic(), root.getPublic(), KEY_CERT_SIGN)
                .addBasicConstraintsExt(true, true, 1)
                .build(null, root.getPrivate(), SHA384 + rootSignature);

        if (markedAnchor) {
            // Point the patched FilePaths.cacerts() at the test keystore
            // before AnchorCertificates reads the marked roots.
            Path file = Files.createTempFile(Path.of("."), "cacerts", ".jks");
            System.setProperty("test.cacerts", file.toString());
            KeyStore cacerts = KeyStore.getInstance("JKS");
            cacerts.load(null, null);
            cacerts.setCertificateEntry("root [jdk]", rootCaCert);

            try (OutputStream out = Files.newOutputStream(file)) {
                cacerts.store(out, "changeit".toCharArray());
            }
        }

        if (linkKey == null) {
            return;
        }

        KeyPair link = generateKeyPair(linkKey);
        KeyPair leaf = generateKeyPair(P256);
        String linkSignature = linkKey.equals(RSA) ? "withRSA" : "withECDSA";

        linkCaCert = CertificateBuilder.newCertificateBuilder("CN=Link CA",
                        link.getPublic(), root.getPublic(), KEY_CERT_SIGN)
                .addBasicConstraintsExt(true, true, 0)
                .build(rootCaCert, root.getPrivate(),
                        linkDigest + rootSignature);

        leafCert = CertificateBuilder.newCertificateBuilder("CN=Leaf",
                        leaf.getPublic(), link.getPublic(), DIGITAL_SIGNATURE)
                .build(linkCaCert, link.getPrivate(), SHA384 + linkSignature);
    }

    private static KeyPair generateKeyPair(String name)
            throws GeneralSecurityException {
        KeyPairGenerator generator;

        if (name.equals(RSA)) {
            generator = KeyPairGenerator.getInstance(RSA);
            generator.initialize(2048);
        } else {
            generator = KeyPairGenerator.getInstance(EC);
            generator.initialize(new ECGenParameterSpec(name));
        }

        return generator.generateKeyPair();
    }
}
