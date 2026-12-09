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

import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.TimeUnit;

import javax.net.ssl.SSLContext;

import com.sun.net.httpserver.HttpsConfigurator;
import com.sun.net.httpserver.HttpsServer;
import jdk.test.lib.net.SimpleSSLContext;

/*
 * @test
 * @summary Verifies that the HTTP client ignores Alt-Svc values whose
 *          port is outside of the valid range, instead of failing the
 *          response or subsequent requests
 * @library /test/lib
 * @build jdk.test.lib.net.SimpleSSLContext
 * @run main/othervm/timeout=240 AltSvcInvalidPortTest
 */
public class AltSvcInvalidPortTest {

    private static final String[] INVALID_ALT_SVCS = {
            "h3=\":0\"",
            "h3=\"localhost:0\"; ma=60",
            "h3=\":443\", h3=\":0\"",
            "h3=\":65536\"",
            "h3=\":70000\"",
    };

    public static void main(String[] args) throws Exception {
        SSLContext sslContext = SimpleSSLContext.findSSLContext();
        for (String altSvc : INVALID_ALT_SVCS) {
            for (HttpClient.Version version : new HttpClient.Version[] {
                    HttpClient.Version.HTTP_2, HttpClient.Version.HTTP_3}) {
                test(sslContext, altSvc, version);
            }
        }
        System.out.println("All tests passed");
    }

    private static void test(SSLContext sslContext, String altSvc,
                             HttpClient.Version version) throws Exception {
        System.out.printf("Testing Alt-Svc: %s with %s client%n", altSvc, version);
        HttpsServer server = HttpsServer.create(
                new InetSocketAddress(InetAddress.getLoopbackAddress(), 0), 0);
        server.setHttpsConfigurator(new HttpsConfigurator(sslContext));
        server.createContext("/", exchange -> {
            byte[] body = "hello".getBytes(StandardCharsets.UTF_8);
            exchange.getResponseHeaders().add("Alt-Svc", altSvc);
            exchange.sendResponseHeaders(200, body.length);
            try (var os = exchange.getResponseBody()) {
                os.write(body);
            }
        });
        server.start();
        try (HttpClient client = HttpClient.newBuilder()
                .sslContext(sslContext)
                .version(version)
                .proxy(HttpClient.Builder.NO_PROXY)
                .build()) {
            URI uri = URI.create("https://localhost:" + server.getAddress().getPort() + "/");
            // the first response carries the invalid Alt-Svc; the following requests
            // to the same origin must not be affected by it
            for (int i = 1; i <= 3; i++) {
                HttpRequest request = HttpRequest.newBuilder(uri).build();
                HttpResponse<String> response = client
                        .sendAsync(request, HttpResponse.BodyHandlers.ofString())
                        .get(60, TimeUnit.SECONDS);
                if (response.statusCode() != 200 || !"hello".equals(response.body())) {
                    throw new AssertionError("request " + i + ": unexpected response "
                            + response.statusCode() + " " + response.body());
                }
                System.out.printf("  request %d: %s %d%n", i, response.version(),
                        response.statusCode());
            }
        } finally {
            server.stop(0);
        }
    }
}
