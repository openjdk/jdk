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
 * @bug 8399583
 * @summary Preserve namespace mappings for prefixes beginning with xml
 * @run junit ${test.main.class}
 */

import java.io.StringReader;
import java.io.StringWriter;

import javax.xml.parsers.DocumentBuilderFactory;
import javax.xml.transform.Transformer;
import javax.xml.transform.TransformerFactory;
import javax.xml.transform.stream.StreamResult;
import javax.xml.transform.stream.StreamSource;

import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

import org.w3c.dom.Document;
import org.w3c.dom.Element;
import org.w3c.dom.NodeList;
import org.xml.sax.InputSource;

import static org.junit.jupiter.api.Assertions.assertEquals;

public class XmlPrefixedNamespace {

    private static final String STYLESHEET = """
            <xsl:stylesheet version="1.0"
                xmlns:xsl="http://www.w3.org/1999/XSL/Transform">
                <xsl:template match="@*|node()">
                    <xsl:copy>
                        <xsl:apply-templates select="@*|node()"/>
                    </xsl:copy>
                </xsl:template>
            </xsl:stylesheet>
            """;

    @ParameterizedTest
    @ValueSource(strings = {"xmlp", "xmlnsP"})
    public void testNamespaceRebinding(String prefix) throws Exception {
        /*
         * The nested Role element rebinds the prefix to urn:untrusted.
         * The following sibling must use the original urn:trusted
         * mapping after the nested declaration goes out of scope.
         */
        String input = """
                <%1$s:env xmlns:%1$s="urn:trusted">
                    <%1$s:Role xmlns:%1$s="urn:untrusted">admin</%1$s:Role>
                    <%1$s:Role>user</%1$s:Role>
                </%1$s:env>
                """.formatted(prefix);

        Transformer transformer = TransformerFactory.newInstance()
                .newTransformer(
                        new StreamSource(new StringReader(STYLESHEET)));

        StringWriter output = new StringWriter();
        transformer.transform(
                new StreamSource(new StringReader(input)),
                new StreamResult(output));

        DocumentBuilderFactory factory =
                DocumentBuilderFactory.newInstance();
        factory.setNamespaceAware(true);

        Document document = factory.newDocumentBuilder().parse(
                new InputSource(new StringReader(output.toString())));

        Element root = document.getDocumentElement();
        assertEquals("env", root.getLocalName());
        assertEquals(prefix, root.getPrefix());
        assertEquals("urn:trusted", root.getNamespaceURI());

        NodeList untrusted =
                document.getElementsByTagNameNS("urn:untrusted", "Role");
        assertEquals(1, untrusted.getLength());
        assertEquals("admin", untrusted.item(0).getTextContent());

        NodeList trusted =
                document.getElementsByTagNameNS("urn:trusted", "Role");
        assertEquals(1, trusted.getLength());
        assertEquals("user", trusted.item(0).getTextContent());
    }
}
