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

package jdk.jpackage.internal.util;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertSame;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertThrowsExactly;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.PrintStream;
import java.io.StringReader;
import java.io.UncheckedIOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Objects;
import java.util.Optional;
import java.util.stream.Stream;
import javax.xml.XMLConstants;
import javax.xml.parsers.DocumentBuilder;
import javax.xml.parsers.DocumentBuilderFactory;
import javax.xml.parsers.ParserConfigurationException;
import javax.xml.xpath.XPathExpressionException;
import javax.xml.xpath.XPathFactory;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.function.Executable;
import org.junit.jupiter.api.io.TempDir;
import org.junit.jupiter.api.parallel.ResourceLock;
import org.junit.jupiter.api.parallel.Resources;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.EnumSource;
import org.junit.jupiter.params.provider.ValueSource;
import org.w3c.dom.DOMImplementation;
import org.w3c.dom.Document;
import org.w3c.dom.Element;
import org.w3c.dom.Node;
import org.xml.sax.EntityResolver;
import org.xml.sax.ErrorHandler;
import org.xml.sax.InputSource;
import org.xml.sax.SAXException;
import org.xml.sax.SAXParseException;

class XmlUtilsTest {

    @Test
    void test_initDocumentBuilderFactory() {

        var dbf = XmlUtils.initDocumentBuilderFactory();

        assertFalse(dbf.isValidating());
        assertFalse(dbf.isNamespaceAware());
    }

    @ParameterizedTest
    @EnumSource(StandardXmlSpec.class)
    void test_initDocumentBuilder_dtd(StandardXmlSpec xmlSpec, @TempDir Path workdir)
            throws SAXException, IOException, XPathExpressionException, ParserConfigurationException {

        final var xml = xmlSpec.value.resolve(workdir);
        final var db = XmlUtils.initDocumentBuilder();

        Document doc;

        switch (xmlSpec) {
            case XML_WITH_UNDEFINED_ENTITY -> {
                // org.xml.sax.SAXParseException; lineNumber: 2; columnNumber: 24; The entity "name" was referenced, but not declared.
                assertThrows(SAXParseException.class, () -> {
                    db.parse(xml);
                });
                return;
            }
            default -> {
                doc = db.parse(xml);
            }
        }

        final var xPath = XPathFactory.newInstance().newXPath();

        final var expectedGreeting = switch (xmlSpec) {
            case    XML_WITH_EMBEDDED_DTD_AND_EXTERNLAL_ENTITY,
                    XML_WITH_EXTERNAL_PARAMETER_ENTITY,
                    XML_WITH_EXTERNLAL_DTD_AND_EXTERNLAL_ENTITY,
                    XML_WITH_EXTERNLAL_DTD_AND_UNDEFINED_ENTITY,
                    XML_WITH_EMBEDDED_DTD_AND_EXTERNLAL_ENTITY_IN_ATTR -> {
                yield "Hello, !";
            }
            default -> {
                yield "Hello, Duke!";
            }
        };

        final var greetingNode = XmlUtils.queryNodes(doc, xPath, "/greeting").map(Element.class::cast).findFirst().orElseThrow();
        final var greeting = switch (xmlSpec) {
            case XML_WITH_EMBEDDED_DTD_AND_EXTERNLAL_ENTITY_IN_ATTR -> greetingNode.getAttribute("value");
            default -> greetingNode.getTextContent();
        };
        assertEquals(expectedGreeting, greeting);
    }

    // These test cases verify the correctness of test fixtures with external entities.
    @ParameterizedTest
    @EnumSource(value = StandardXmlSpec.class, names = {
            "XML_WITH_EMBEDDED_DTD_AND_EXTERNLAL_ENTITY",
            "XML_WITH_EXTERNAL_PARAMETER_ENTITY",
            "XML_WITH_EXTERNLAL_DTD_AND_EXTERNLAL_ENTITY",
            "XML_WITH_EMBEDDED_DTD_AND_EXTERNLAL_ENTITY_IN_ATTR",
    })
    void test_externalEntity(StandardXmlSpec xmlSpec, @TempDir Path workdir)
            throws ParserConfigurationException, SAXException, IOException {

        var dbf = DocumentBuilderFactory.newDefaultInstance();

        dbf.setAttribute(XMLConstants.ACCESS_EXTERNAL_DTD, "file");
        var doc = dbf.newDocumentBuilder().parse(xmlSpec.value.resolve(workdir));
        var actual = switch (xmlSpec) {
            case XML_WITH_EMBEDDED_DTD_AND_EXTERNLAL_ENTITY_IN_ATTR -> doc.getDocumentElement().getAttribute("value");
            default -> doc.getDocumentElement().getTextContent();
        };
        assertEquals("Hello, Duke!", actual);
    }

    @ParameterizedTest
    @EnumSource(ErrorHandlerMethod.class)
    @ResourceLock(Resources.SYSTEM_ERR)
    @ResourceLock(Resources.SYSTEM_OUT)
    void test_configure(ErrorHandlerMethod m) throws Throwable {

        assertSilent(() -> {
            final var db = new RecordingDocumentBuilder();
            assertSame(db, XmlUtils.configure(db));
            assertNotNull(db.errorHandler);

            final var ex = new SAXParseException("Foo", null, null, 34, 75);
            switch (m) {
                case WARNING -> db.errorHandler.warning(ex);
                case ERROR -> db.errorHandler.error(ex);
                case FATAL_ERROR -> {
                    assertSame(ex, assertThrowsExactly(ex.getClass(), () -> {
                        db.errorHandler.fatalError(ex);
                    }));
                }
            }
        });
    }

    @ParameterizedTest
    @ValueSource(strings = {
            "<foo>",
            "<foo>&bar;</foo>",
    })
    @ResourceLock(Resources.SYSTEM_ERR)
    @ResourceLock(Resources.SYSTEM_OUT)
    void test_initDocumentBuilder_silent(String xml) throws Throwable {

        assertSilent(() -> {
            var db = XmlUtils.initDocumentBuilder();
            assertThrowsExactly(SAXParseException.class,
                    () -> db.parse(new InputSource(new StringReader(xml))));
        });
    }

    enum ErrorHandlerMethod {
        WARNING,
        ERROR,
        FATAL_ERROR,
        ;
    }

    private static void assertSilent(Executable action) throws Throwable {
        var originalErr = System.err;
        var originalOut = System.out;
        var output = new ByteArrayOutputStream();
        try (var stream = new PrintStream(output, true, StandardCharsets.UTF_8)) {
            System.setErr(stream);
            try {
                System.setOut(stream);
                try {
                    action.execute();
                } finally {
                    System.setOut(originalOut);
                }
            } finally {
                System.setErr(originalErr);
            }
        }
        assertEquals("", output.toString(StandardCharsets.UTF_8));
    }

    private static final class RecordingDocumentBuilder extends DocumentBuilder {

        @Override
        public Document parse(InputSource is) throws SAXException, IOException {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean isNamespaceAware() {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean isValidating() {
            throw new UnsupportedOperationException();
        }

        @Override
        public void setEntityResolver(EntityResolver er) {
            throw new UnsupportedOperationException();
        }

        @Override
        public void setErrorHandler(ErrorHandler eh) {
            errorHandler = eh;
        }

        @Override
        public Document newDocument() {
            throw new UnsupportedOperationException();
        }

        @Override
        public DOMImplementation getDOMImplementation() {
            throw new UnsupportedOperationException();
        }

        ErrorHandler errorHandler;
    }

    record ExternalEntity(String systemId, String content) {

        ExternalEntity {
            Objects.requireNonNull(systemId);
            Objects.requireNonNull(content);
        }

        void resolve(Path dir) {
            try {
                Files.writeString(dir.resolve(systemId), content);
            } catch (IOException ex) {
                throw new UncheckedIOException(ex);
            }
        }
    }

    record XmlSpec(
            String xml,
            Optional<ExternalEntity> externalDTD,
            Optional<ExternalEntity> externalEntity) {

        XmlSpec {
            Objects.requireNonNull(xml);
            Objects.requireNonNull(externalDTD);
            Objects.requireNonNull(externalEntity);
        }

        InputSource resolve(Path dir) {

            Stream.of(externalDTD, externalEntity).flatMap(Optional::stream).forEach(v -> {
                v.resolve(dir);
            });

            var source = new InputSource(new ByteArrayInputStream(xml.getBytes(StandardCharsets.UTF_8)));
            source.setSystemId(dir.resolve("greeting.xml").toUri().toString());
            return source;
        }
    }

    enum StandardXmlSpec {

        XML_WITH_UNDEFINED_ENTITY(new XmlSpec("""
<?xml version="1.0" encoding="UTF-8"?>
<greeting>Hello, &name;!</greeting>
                """, Optional.empty(), Optional.empty())),

        XML_WITH_EMBEDDED_DTD(new XmlSpec("""
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE greeting [
  <!ELEMENT greeting (#PCDATA)>
]>
<greeting>Hello, Duke!</greeting>
                """, Optional.empty(), Optional.empty())),

        XML_WITH_EXTERNLAL_DTD(new XmlSpec("""
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE greeting SYSTEM "greeting.dtd">
<greeting>Hello, Duke!</greeting>
                """,
                Optional.of(new ExternalEntity("greeting.dtd", """
<!ELEMENT greeting (#PCDATA)>
                        """)), Optional.empty())),

        XML_WITH_EMBEDDED_ENTITY(new XmlSpec("""
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE greeting [
  <!ELEMENT greeting (#PCDATA)>
  <!ENTITY name "Duke">
]>
<greeting>Hello, &name;!</greeting>
                """, Optional.empty(), Optional.empty())),

        XML_WITH_EMBEDDED_DTD_AND_EXTERNLAL_ENTITY(new XmlSpec("""
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE greeting [
  <!ELEMENT greeting (#PCDATA)>
  <!ENTITY name SYSTEM "name.txt">
]>
<greeting>Hello, &name;!</greeting>
                """, Optional.empty(), Optional.of(new ExternalEntity("name.txt", "Duke")))),

        XML_WITH_EMBEDDED_DTD_AND_EXTERNLAL_ENTITY_IN_ATTR(new XmlSpec("""
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE greeting [
  <!ENTITY % definitions SYSTEM "name.dtd">
  %definitions;
  <!ENTITY name "">
]>
<greeting value="Hello, &name;!"/>
                """, Optional.empty(), Optional.of(new ExternalEntity("name.dtd", "<!ENTITY name \"Duke\">")))),

        XML_WITH_EXTERNAL_PARAMETER_ENTITY(new XmlSpec("""
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE greeting [
  <!ELEMENT greeting (#PCDATA)>
  <!ENTITY % external SYSTEM "name.dtd">
  %external;
  <!ENTITY name "">
]>
<greeting>Hello, &name;!</greeting>
                """, Optional.empty(), Optional.of(new ExternalEntity("name.dtd", """
<!ENTITY name "Duke">
                """)))),

        XML_WITH_EXTERNLAL_DTD_AND_EXTERNLAL_ENTITY(new XmlSpec("""
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE greeting SYSTEM "greeting.dtd">
<greeting>Hello, &name;!</greeting>
                """, Optional.of(new ExternalEntity("greeting.dtd", """
<!ELEMENT greeting (#PCDATA)>
<!ENTITY name SYSTEM "name.txt">
                """)), Optional.of(new ExternalEntity("name.txt", "Duke")))),

        XML_WITH_EXTERNLAL_DTD_AND_UNDEFINED_ENTITY(new XmlSpec("""
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE greeting SYSTEM "greeting.dtd">
<greeting>Hello, &name;!</greeting>
                """, Optional.of(new ExternalEntity("greeting.dtd", """
<!ELEMENT greeting (#PCDATA)>
                """)), Optional.empty())),

        ;

        StandardXmlSpec(XmlSpec value) {
            this.value = Objects.requireNonNull(value);
        }

        private final XmlSpec value;
    }
}
