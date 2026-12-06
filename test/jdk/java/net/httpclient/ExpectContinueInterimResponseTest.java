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
 * @summary Verifies that interim responses received after the request body of an
 *          expect-continue request has been sent are not returned as the final response
 * @library /test/lib /test/jdk/java/net/httpclient/lib
 * @build jdk.test.lib.net.SimpleSSLContext jdk.httpclient.test.lib.common.HttpServerAdapters
 * @run junit ${test.main.class}
 */

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpClient.Version;
import java.net.http.HttpRequest;
import java.net.http.HttpRequest.BodyPublishers;
import java.net.http.HttpResponse;
import java.net.http.HttpResponse.BodyHandlers;
import java.util.stream.Stream;
import javax.net.ssl.SSLContext;

import jdk.httpclient.test.lib.common.HttpServerAdapters;
import jdk.test.lib.net.SimpleSSLContext;
import jdk.test.lib.net.URIBuilder;

import org.junit.jupiter.api.AfterAll;
import org.junit.jupiter.api.BeforeAll;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.Arguments;
import org.junit.jupiter.params.provider.MethodSource;

import static java.net.http.HttpClient.Version.HTTP_2;
import static java.net.http.HttpClient.Version.HTTP_3;
import static java.net.http.HttpOption.H3_DISCOVERY;
import static java.net.http.HttpOption.Http3DiscoveryMode.HTTP_3_URI_ONLY;
import static java.nio.charset.StandardCharsets.UTF_8;
import static org.junit.jupiter.api.Assertions.assertEquals;

class ExpectContinueInterimResponseTest implements HttpServerAdapters {

    private static final String REQUEST_BODY = "request";
    private static final String RESPONSE_BODY = "final";
    private static final String LATE_CONTINUE_PATH = "/late-continue";
    private static final String EARLY_HINTS_AFTER_CONTINUE_PATH = "/early-hints-after-continue";

    private static final SSLContext SSL_CONTEXT = SimpleSSLContext.findSSLContext();

    private static HttpTestServer http2Server;
    private static HttpTestServer http3Server;

    @BeforeAll
    static void startServers() throws IOException {
        http2Server = startServer(HttpTestServer.create(HTTP_2, SSL_CONTEXT));
        http3Server = startServer(HttpTestServer.create(HTTP_3_URI_ONLY, SSL_CONTEXT));
    }

    @AfterAll
    static void stopServers() {
        http2Server.stop();
        http3Server.stop();
    }

    static Stream<Arguments> interimResponses() {
        return Stream.of(
                Arguments.of(HTTP_2, LATE_CONTINUE_PATH),
                Arguments.of(HTTP_2, EARLY_HINTS_AFTER_CONTINUE_PATH),
                Arguments.of(HTTP_3, LATE_CONTINUE_PATH),
                Arguments.of(HTTP_3, EARLY_HINTS_AFTER_CONTINUE_PATH));
    }

    @ParameterizedTest
    @MethodSource("interimResponses")
    void finalResponseIsReturned(Version version, String path) throws Exception {
        try (HttpClient client = newClient(version)) {
            HttpResponse<String> response = client.send(newRequest(version, path),
                    BodyHandlers.ofString(UTF_8));

            assertEquals(200, response.statusCode());
            assertEquals(RESPONSE_BODY, response.body());
        }
    }

    private static HttpTestServer startServer(HttpTestServer server) {
        server.addHandler(new InterimAfterRequestBodyHandler(false, 100), LATE_CONTINUE_PATH);
        server.addHandler(new InterimAfterRequestBodyHandler(true, 103),
                EARLY_HINTS_AFTER_CONTINUE_PATH);
        server.start();
        return server;
    }

    private HttpClient newClient(Version version) {
        HttpClient.Builder builder = version == HTTP_3
                ? newClientBuilderForH3()
                : HttpClient.newBuilder();
        return builder.version(version)
                .sslContext(SSL_CONTEXT)
                .proxy(HttpClient.Builder.NO_PROXY)
                .build();
    }

    private static HttpRequest newRequest(Version version, String path) {
        HttpTestServer server = version == HTTP_3 ? http3Server : http2Server;
        URI uri = URIBuilder.newBuilder()
                .scheme("https")
                .loopback()
                .port(server.getAddress().getPort())
                .path(path)
                .buildUnchecked();
        HttpRequest.Builder builder = HttpRequest.newBuilder(uri)
                .version(version)
                .expectContinue(true)
                .POST(BodyPublishers.ofString(REQUEST_BODY));
        if (version == HTTP_3) {
            builder.setOption(H3_DISCOVERY, HTTP_3_URI_ONLY);
        }
        return builder.build();
    }

    private record InterimAfterRequestBodyHandler(boolean continueBeforeRequestBody,
                                                  int interimStatusAfterRequestBody)
            implements HttpTestHandler {

        @Override
        public void handle(HttpTestExchange exchange) throws IOException {
            if (continueBeforeRequestBody) {
                exchange.sendResponseHeaders(100, -1);
            }
            try (InputStream requestBody = exchange.getRequestBody()) {
                requestBody.readAllBytes();
            }
            exchange.sendResponseHeaders(interimStatusAfterRequestBody, -1);
            byte[] responseBody = RESPONSE_BODY.getBytes(UTF_8);
            exchange.sendResponseHeaders(200, responseBody.length);
            try (OutputStream out = exchange.getResponseBody()) {
                out.write(responseBody);
            }
        }
    }
}
