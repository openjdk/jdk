/*
 * Copyright (c) 2009, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @bug 8394202
 * @summary AuthorizationData.writeAuth must write the count before entries
 * @modules java.security.jgss/sun.security.krb5
 *          java.security.jgss/sun.security.krb5.internal
 *          java.security.jgss/sun.security.krb5.internal.ccache:+open
 * @run main/othervm AuthDataCCacheTest
 */
import sun.security.krb5.internal.AuthorizationData;
import sun.security.krb5.internal.AuthorizationDataEntry;
import sun.security.krb5.internal.ccache.CCacheOutputStream;
import sun.security.krb5.internal.ccache.CCacheInputStream;
import java.io.*;

public class AuthDataCCacheTest {
    public static void main(String[] args) throws Exception {
        // 1. Construct a non-empty AuthorizationData
        AuthorizationDataEntry[] entries = new AuthorizationDataEntry[] {
            new AuthorizationDataEntry(1, new byte[]{0x01, 0x02}),
            new AuthorizationDataEntry(2, new byte[]{0x03})
        };
        AuthorizationData original = new AuthorizationData(entries);

        // 2. Write into ccache (simulate the Credentials writing process)
        ByteArrayOutputStream baos = new ByteArrayOutputStream();
        CCacheOutputStream cos = new CCacheOutputStream(baos);
        original.writeAuth(cos);
        cos.close();

        // 3. Read back from ccache
        ByteArrayInputStream bais = new ByteArrayInputStream(baos.toByteArray());
        CCacheInputStream cis = new CCacheInputStream(bais);
        Method readAuthMethod = CCacheInputStream.class.getDeclaredMethod("readAuth");
        readAuthMethod.setAccessible(true);
        AuthorizationDataEntry[] readBack = (AuthorizationDataEntry[]) readAuthMethod.invoke(cis);

        // 4. Verify
        if (readBack == null || readBack.length != entries.length) {
            throw new RuntimeException("Auth data count mismatch: expected " + entries.length
                + ", got " + (readBack == null ? "null" : readBack.length));
        }
        for (int i = 0; i < entries.length; i++) {
            if (readBack[i].adType() != entries[i].adType()) {
                throw new RuntimeException("Type mismatch at " + i);
            }
        }
        System.out.println("Test passed");
    }
}
