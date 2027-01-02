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
 * @bug 8400445
 * @summary KRB-ERROR with absent or empty e-text must not cause
 *          unchecked exceptions
 * @modules java.security.jgss/sun.security.krb5
 *          java.security.jgss/sun.security.krb5.internal
 * @run junit ${test.main.class}
 */

import sun.security.krb5.KrbApRep;
import sun.security.krb5.KrbApReq;
import sun.security.krb5.KrbException;
import sun.security.krb5.PrincipalName;
import sun.security.krb5.internal.KRBError;
import sun.security.krb5.internal.KerberosTime;
import sun.security.krb5.internal.Krb5;

import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.NullAndEmptySource;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class KrbApErrorWithoutText {

    private static byte[] createKrbError(String eText) throws Exception {
        /*
         * Create a KRB-ERROR message with an absent or empty e-text.
         * The message is passed to the AP-REQ and AP-REP parsers to
         * exercise their KRB-ERROR handling paths.
         */
        KRBError error = new KRBError(
                null, null, null,
                new KerberosTime(System.currentTimeMillis()),
                0, Krb5.KRB_ERR_GENERIC, null,
                new PrincipalName("krbtgt/TEST.REALM@TEST.REALM",
                        PrincipalName.KRB_NT_SRV_INST),
                eText, null);

        return error.asn1Encode();
    }

    @ParameterizedTest
    @NullAndEmptySource
    public void testKrbApReq(String eText) throws Exception {
        byte[] encoded = createKrbError(eText);

        // KRB-ERROR must result in KrbException, not an unchecked exception.
        KrbException ex = assertThrows(KrbException.class,
                () -> new KrbApReq(encoded, null, null));

        assertEquals(Krb5.KRB_ERR_GENERIC, ex.returnCode());
    }

    @ParameterizedTest
    @NullAndEmptySource
    public void testKrbApRep(String eText) throws Exception {
        byte[] encoded = createKrbError(eText);

        // KRB-ERROR must result in KrbException, not an unchecked exception.
        KrbException ex = assertThrows(KrbException.class,
                () -> new KrbApRep(encoded, null, null));

        assertEquals(Krb5.KRB_ERR_GENERIC, ex.returnCode());
    }
}
