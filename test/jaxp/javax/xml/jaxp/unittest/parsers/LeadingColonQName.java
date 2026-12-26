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
 * @bug 8399581
 * @summary Namespace-aware XML 1.0 parser must reject leading-colon QNames
 * @run junit ${test.main.class}
 */

import java.io.StringReader;

import javax.xml.parsers.DocumentBuilderFactory;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

import org.w3c.dom.Document;
import org.xml.sax.InputSource;
import org.xml.sax.SAXParseException;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;

public class LeadingColonQName {

    /*
     * A QName must begin with an NCName. A leading colon is
     * invalid for both element and attribute names when
     * namespace processing is enabled.
     */
    @ParameterizedTest
    @ValueSource(strings = {
            "<r :a='EVIL' a='SAFE'/>",
            "<:r/>"
    })
    public void testLeadingColonQName(String xml) throws Exception {
        DocumentBuilderFactory factory =
                DocumentBuilderFactory.newInstance();
        factory.setNamespaceAware(true);

        assertThrows(SAXParseException.class, () ->
                factory.newDocumentBuilder().parse(
                        new InputSource(new StringReader(xml))));
    }

    /*
     * Verify that a valid QName with a namespace prefix
     * is still accepted.
     */
    @Test
    public void testValidQName() throws Exception {
        String xml = "<p:r xmlns:p='urn:test' p:a='SAFE'/>";

        DocumentBuilderFactory factory =
                DocumentBuilderFactory.newInstance();
        factory.setNamespaceAware(true);

        Document document = factory.newDocumentBuilder().parse(
                new InputSource(new StringReader(xml)));

        assertEquals("r", document.getDocumentElement().getLocalName());
        assertEquals("urn:test",
                document.getDocumentElement().getNamespaceURI());
        assertEquals("SAFE",
                document.getDocumentElement()
                        .getAttributeNS("urn:test", "a"));
    }
}
