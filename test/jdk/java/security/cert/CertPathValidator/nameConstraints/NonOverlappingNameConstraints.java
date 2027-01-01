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
 * @bug 8401073
 * @summary validate() must not throw undocumented exceptions on non-overlapping name constraints
 * @modules java.base/sun.security.x509 java.base/sun.security.util
 * @run junit ${test.main.class}
 */

import java.io.ByteArrayInputStream;
import java.math.BigInteger;
import java.security.KeyPair;
import java.security.KeyPairGenerator;
import java.security.SecureRandom;
import java.security.cert.CertPath;
import java.security.cert.CertPathValidator;
import java.security.cert.CertificateException;
import java.security.cert.CertificateFactory;
import java.security.cert.PKIXParameters;
import java.security.cert.TrustAnchor;
import java.security.cert.X509Certificate;
import java.time.Instant;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import javax.net.ssl.TrustManager;
import javax.net.ssl.TrustManagerFactory;
import javax.net.ssl.X509TrustManager;

import org.junit.jupiter.api.Test;
import sun.security.x509.AlgorithmId;
import sun.security.x509.BasicConstraintsExtension;
import sun.security.x509.CertificateAlgorithmId;
import sun.security.x509.CertificateExtensions;
import sun.security.x509.CertificateSerialNumber;
import sun.security.x509.CertificateValidity;
import sun.security.x509.CertificateVersion;
import sun.security.x509.CertificateX509Key;
import sun.security.x509.GeneralName;
import sun.security.x509.GeneralSubtree;
import sun.security.x509.GeneralSubtrees;
import sun.security.x509.NameConstraintsExtension;
import sun.security.x509.RFC822Name;
import sun.security.x509.DNSName;
import sun.security.x509.IPAddressName;
import sun.security.x509.OtherName;
import sun.security.x509.X509CertImpl;
import sun.security.x509.X509CertInfo;
import sun.security.x509.X500Name;
import sun.security.util.ObjectIdentifier;

import static org.junit.jupiter.api.Assertions.assertTrue;

public class NonOverlappingNameConstraints {

    @Test
    void rfc822NonOverlappingSubtrees() throws Exception {
        List<String> failures = new ArrayList<>();
        scenario(failures, "RFC822: domain-a.com vs domain-b.com",
                new GeneralName(new RFC822Name("domain-a.com")),
                new GeneralName(new RFC822Name("domain-b.com")));
        assertNoLeaks(failures);
    }

    @Test
    void dnsNonOverlappingSubtrees() throws Exception {
        List<String> failures = new ArrayList<>();
        scenario(failures, "DNS: example.com vs otherdomain.com",
                new GeneralName(new DNSName("example.com")),
                new GeneralName(new DNSName("otherdomain.com")));
        assertNoLeaks(failures);
    }

    @Test
    void mixedConstraintTypesControl() throws Exception {
        List<String> failures = new ArrayList<>();
        scenario(failures, "CONTROL: DNS vs RFC822 (different types)",
                new GeneralName(new DNSName("example.com")),
                new GeneralName(new RFC822Name("other.com")));
        assertNoLeaks(failures);
    }

    @Test
    void ipNonOverlappingHostAddresses() throws Exception {
        List<String> failures = new ArrayList<>();
        scenario(failures, "IP host: 10.0.0.1 vs 192.168.1.1",
                new GeneralName(new IPAddressName("10.0.0.1")),
                new GeneralName(new IPAddressName("192.168.1.1")));
        assertNoLeaks(failures);
    }

    @Test
    void ipNonOverlappingSubnets() throws Exception {
        List<String> failures = new ArrayList<>();
        scenario(failures, "IP subnet: 10.0.0.0/8 vs 192.168.0.0/16",
                new GeneralName(new IPAddressName("10.0.0.0/255.0.0.0")),
                new GeneralName(new IPAddressName("192.168.0.0/255.255.0.0")));
        assertNoLeaks(failures);
    }

    @Test
    void otherNameNonOverlappingSubtrees() throws Exception {
        List<String> failures = new ArrayList<>();
        ObjectIdentifier oid = ObjectIdentifier.of("1.2.3.4");
        scenario(failures, "OtherName: OID 1.2.3.4 value 0102 vs 0304",
                new GeneralName(new OtherName(oid, new byte[]{1, 2})),
                new GeneralName(new OtherName(oid, new byte[]{3, 4})));
        assertNoLeaks(failures);
    }

    private static void assertNoLeaks(List<String> failures) {
        assertTrue(failures.isEmpty(),
                "Undocumented exception(s) leaked from certificate path validation:\n  - "
                        + String.join("\n  - ", failures));
    }

    private static void scenario(List<String> failures, String label,
            GeneralName nc1, GeneralName nc2) throws Exception {
        System.out.println("=== " + label + " ===");

        KeyPair rootKp = genKey();
        KeyPair inter1Kp = genKey();
        KeyPair inter2Kp = genKey();
        KeyPair leafKp = genKey();

        String rootDn = "CN=Root CA";
        String inter1Dn = "CN=Intermediate CA One";
        String inter2Dn = "CN=Intermediate CA Two";
        String leafDn = "CN=Leaf One";

        X509Certificate rootCert = makeCert(rootDn, rootKp.getPublic(),
                rootDn, rootKp.getPrivate(), true, null);
        X509Certificate inter1Cert = makeCert(inter1Dn, inter1Kp.getPublic(),
                rootDn, rootKp.getPrivate(), true, ncPermitted(nc1));
        X509Certificate inter2Cert = makeCert(inter2Dn, inter2Kp.getPublic(),
                inter1Dn, inter1Kp.getPrivate(), true, ncPermitted(nc2));
        X509Certificate leafCert = makeCert(leafDn, leafKp.getPublic(),
                inter2Dn, inter2Kp.getPrivate(), false, null);

        rootCert = roundTrip(rootCert);
        inter1Cert = roundTrip(inter1Cert);
        inter2Cert = roundTrip(inter2Cert);
        leafCert = roundTrip(leafCert);

        CertificateFactory cf = CertificateFactory.getInstance("X.509");
        CertPath cp = cf.generateCertPath(
                Arrays.asList(leafCert, inter2Cert, inter1Cert));
        PKIXParameters params = new PKIXParameters(
                Collections.singleton(new TrustAnchor(rootCert, null)));
        params.setRevocationEnabled(false);

        try {
            CertPathValidator.getInstance("PKIX").validate(cp, params);
            System.out.println("  validate(): accepted");
        } catch (java.security.GeneralSecurityException e) {
            System.out.println("  validate(): documented " + e.getClass().getName()
                    + ": " + e.getMessage());
        } catch (Throwable t) {
            failures.add(label + " [validate()]: " + describe(t));
            System.out.println("  validate(): UNDOCUMENTED " + describe(t));
        }

        KeyStoreHolder ksHolder = new KeyStoreHolder();
        X509TrustManager tm = ksHolder.trustManagerFor(rootCert);
        try {
            tm.checkServerTrusted(
                    new X509Certificate[]{leafCert, inter2Cert, inter1Cert},
                    "ECDHE_ECDSA");
            System.out.println("  checkServerTrusted(): accepted");
        } catch (CertificateException e) {
            System.out.println("  checkServerTrusted(): documented "
                    + e.getClass().getName() + ": " + e.getMessage());
        } catch (Throwable t) {
            failures.add(label + " [checkServerTrusted()]: " + describe(t));
            System.out.println("  checkServerTrusted(): UNDOCUMENTED " + describe(t));
        }
    }

    private static String describe(Throwable t) {
        StringBuilder sb = new StringBuilder();
        sb.append(t.getClass().getName()).append(": ").append(t.getMessage());
        StackTraceElement[] st = t.getStackTrace();
        for (int i = 0; i < Math.min(5, st.length); i++) {
            sb.append("\n      at ").append(st[i]);
        }
        return sb.toString();
    }

    private static KeyPair genKey() throws Exception {
        KeyPairGenerator kpg = KeyPairGenerator.getInstance("EC");
        kpg.initialize(256);
        return kpg.generateKeyPair();
    }

    private static NameConstraintsExtension ncPermitted(GeneralName gn)
            throws Exception {
        GeneralSubtrees permitted = new GeneralSubtrees();
        permitted.add(new GeneralSubtree(gn, 0, -1));
        return new NameConstraintsExtension(permitted, null);
    }

    private static X509Certificate makeCert(String dn, java.security.PublicKey pub,
            String issuerDn, java.security.PrivateKey signKey, boolean ca,
            NameConstraintsExtension ncExt) throws Exception {
        X509CertInfo info = new X509CertInfo();
        info.setVersion(new CertificateVersion(CertificateVersion.V3));
        info.setValidity(new CertificateValidity(
                Instant.ofEpochMilli(System.currentTimeMillis() - 86_400_000L),
                Instant.ofEpochMilli(System.currentTimeMillis() + 86_400_000L * 365)));
        info.setSerialNumber(new CertificateSerialNumber(
                new BigInteger(64, new SecureRandom())));
        info.setSubject(new X500Name(dn));
        info.setIssuer(new X500Name(issuerDn));
        info.setKey(new CertificateX509Key(pub));
        info.setAlgorithmId(new CertificateAlgorithmId(
                AlgorithmId.get("SHA256withECDSA")));
        CertificateExtensions ce = new CertificateExtensions();
        if (ca) {
            ce.setExtension(BasicConstraintsExtension.NAME,
                    new BasicConstraintsExtension(true, -1));
        }
        if (ncExt != null) {
            ce.setExtension(NameConstraintsExtension.NAME, ncExt);
        }
        info.setExtensions(ce);
        return X509CertImpl.newSigned(info, signKey, "SHA256withECDSA");
    }

    private static X509Certificate roundTrip(X509Certificate cert) throws Exception {
        CertificateFactory cf = CertificateFactory.getInstance("X.509");
        return (X509Certificate) cf.generateCertificate(
                new ByteArrayInputStream(cert.getEncoded()));
    }

    private static final class KeyStoreHolder {
        X509TrustManager trustManagerFor(X509Certificate rootCert) throws Exception {
            java.security.KeyStore ks = java.security.KeyStore.getInstance("PKCS12");
            ks.load(null, "changeit".toCharArray());
            ks.setCertificateEntry("root", rootCert);
            TrustManagerFactory tmf = TrustManagerFactory.getInstance("PKIX");
            tmf.init(ks);
            for (TrustManager tm : tmf.getTrustManagers()) {
                if (tm instanceof X509TrustManager) {
                    return (X509TrustManager) tm;
                }
            }
            throw new IllegalStateException("No X509TrustManager found");
        }
    }
}