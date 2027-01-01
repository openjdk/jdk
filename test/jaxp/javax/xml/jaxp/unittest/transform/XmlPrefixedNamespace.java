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
import java.util.ArrayList;
import java.util.List;
import java.util.stream.Stream;

import javax.xml.parsers.DocumentBuilderFactory;
import javax.xml.transform.Transformer;
import javax.xml.transform.TransformerFactory;
import javax.xml.transform.sax.SAXResult;
import javax.xml.transform.stream.StreamResult;
import javax.xml.transform.stream.StreamSource;

import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.Arguments;
import org.junit.jupiter.params.provider.MethodSource;

import org.w3c.dom.Document;
import org.w3c.dom.Element;
import org.w3c.dom.NodeList;
import org.xml.sax.Attributes;
import org.xml.sax.InputSource;
import org.xml.sax.helpers.DefaultHandler;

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

    private static final String INPUT = """
            <%1$s:env xmlns:%1$s="urn:trusted">
                <%1$s:Role xmlns:%1$s="urn:untrusted">admin</%1$s:Role>
                <%1$s:Role>user</%1$s:Role>
            </%1$s:env>
            """;

    static Stream<Arguments> testCases() {
        return Stream.of("xmlp", "xmlnsP", "p")
                .flatMap(prefix -> Stream.of(
                        Arguments.of(prefix, false),
                        Arguments.of(prefix, true)));
    }

    private static Transformer newTransformer(boolean identity)
            throws Exception {
        TransformerFactory factory = TransformerFactory.newInstance();

        return identity
                ? factory.newTransformer()
                : factory.newTransformer(
                        new StreamSource(new StringReader(STYLESHEET)));
    }

    @ParameterizedTest
    @MethodSource("testCases")
    public void testNamespaceRebinding(String prefix, boolean identity)
            throws Exception {
        Transformer transformer = newTransformer(identity);

        StringWriter output = new StringWriter();
        transformer.transform(
                new StreamSource(new StringReader(INPUT.formatted(prefix))),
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

    @ParameterizedTest
    @MethodSource("testCases")
    public void testSAXNamespaceRebinding(String prefix, boolean identity)
            throws Exception {
        List<String> events = new ArrayList<>();

        DefaultHandler handler = new DefaultHandler() {
            @Override
            public void startPrefixMapping(String prefix, String uri) {
                events.add("mapping:" + prefix + ":" + uri);
            }

            @Override
            public void endPrefixMapping(String prefix) {
                events.add("unmapping:" + prefix);
            }

            @Override
            public void startElement(String uri, String localName,
                                     String qName, Attributes attributes) {
                events.add("start:" + uri + ":" + localName);
            }

            @Override
            public void endElement(String uri, String localName,
                                   String qName) {
                events.add("end:" + uri + ":" + localName);
            }
        };

        newTransformer(identity).transform(
                new StreamSource(new StringReader(INPUT.formatted(prefix))),
                new SAXResult(handler));

        assertEquals(List.of(
                "mapping:" + prefix + ":urn:trusted",
                "start:urn:trusted:env",
                "mapping:" + prefix + ":urn:untrusted",
                "start:urn:untrusted:Role",
                "end:urn:untrusted:Role",
                "unmapping:" + prefix,
                "start:urn:trusted:Role",
                "end:urn:trusted:Role",
                "end:urn:trusted:env",
                "unmapping:" + prefix
        ), events);
    }
}
