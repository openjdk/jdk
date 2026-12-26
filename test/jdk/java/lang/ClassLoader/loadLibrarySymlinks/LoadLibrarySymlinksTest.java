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

import java.io.IOException;
import java.nio.file.AccessDeniedException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Locale;

import jtreg.SkippedException;

import static jdk.test.lib.Asserts.assertEquals;
import static jdk.test.lib.Asserts.assertFalse;
import static jdk.test.lib.Asserts.assertTrue;
import static jdk.test.lib.Asserts.fail;
import static jdk.test.lib.Platform.isWindows;

/*
 * @test
 * @bug 8348828
 * @library /test/lib/
 * @run main/othervm/native --enable-native-access=ALL-UNNAMED -Xcheck:jni LoadLibrarySymlinksTest
 * @summary System.load(filePath) loads the indicated file; if file does not have an extension, then
 *          ".DLL" is appended on Windows _before_ following symlinks rather than afterwards.
 */
public class LoadLibrarySymlinksTest {
    private static int libraryLoadedCount = 0;

    /*
     * Called by JNI_OnLoad when the native library is loaded
     */
    static void nativeLibraryLoaded() {
        libraryLoadedCount++;
    }

    // the native library built from libLoadLibrarySymlinks.c
    private static Path testNativeLibraryPath;
    private static Path workingDirectory;
    private static int contextCount = 0;

    public static void main(String[] args) throws IOException {
        testNativeLibraryPath = Path.of(System.getProperty("test.nativepath")).resolve(
                System.mapLibraryName("LoadLibrarySymlinks")).toRealPath();
        // System.load() expects absolute paths, so let's start from one.
        workingDirectory = Path.of("").toAbsolutePath();

        // simple case
        withLibrary("lib.dll").assertLoad("lib.dll");

        // ./ or ../ in paths
        withLibrary("lib.dll").assertLoad("././lib.dll");
        {
            Context context = withLibrary("lib.dll");
            context.assertLoad("../" + context.dirPath.getFileName() + "/lib.dll");
        }

        // symlinks
        withLibraryAndSymlink("source.dll", "target.dll").assertLoad("source.dll");
        withLibraryAndSymlink("source.dll", "target").assertLoad("source.dll"); // JDK-8348828

        // Two symlinks pointing to the same library
        {
            Context context = withLibraryAndSymlink("source1.dll", "target.dll")
                    .link("source2.dll", "target.dll");
            context.assertLoad("source2.dll"); // loads target.dll(via link from source2.dll)
            // Would load target.dll (via symlink from source1.dll), but that's already loaded.
            context.assertNoLoad("source1.dll");
        }

        {
            Context context = withLibrary("lib");
            if (isWindows()) {
                context.assertNotALibrary("lib"); // tries to load lib.dll, which doesn't exist
            } else {
                context.assertLoad("lib");
            }
        }

        if (isWindows()) {
            // Load libraries via alias spellings (trailing ".", missing ".dll").
            testWindowsRegularFiles();
            testWindowsSymlinks();
            testWindowsDeduplicate();
        }
    }

    /**
     * Returns the sibling of the given filename: if {@code file} ends in ".dll" (ignoring case)
     * then the returned value will have no file extension; else, it will have ".dll" appended.
     */
    static String dllSiblingFor(String file) {
        if (!isWindows()) {
            throw new IllegalStateException("dllSiblingFor called on non-Windows");
        }
        String s = file.toLowerCase(Locale.ROOT);
        return s.endsWith(".dll") ? s.substring(0, s.length() - 4) : (s + ".dll");
    }

    static Context withLibrary(String file) throws IOException {
        return Context.create().createLibrary(file);
    }

    static Context withLibraryAndDllSibling(String file) throws IOException {
        return Context.create().createLibrary(file).createNonLibrary(dllSiblingFor(file));
    }

    static Context withLibraryAndSymlink(String source, String target) throws IOException {
        return Context
                .create()
                .createLibrary(target)
                .link(source, target);
    }

    static Context withLibrarySymlinkAndDllSibling(String source, String target)
            throws IOException {
        return withLibraryAndSymlink(source, target)
                .createNonLibrary(dllSiblingFor(source));
    }

    private static void testWindowsRegularFiles() throws IOException {
        withLibraryAndDllSibling("lib.dll").assertLoad("lib.dll");
        withLibraryAndDllSibling("lib.dll").assertLoad("lib");
        withLibraryAndDllSibling("lib.dll").assertLoad("lib.");

        withLibrary("lib").assertLibraryDoesNotExist("lib.dll"); // lib.dll, doesn't exist
        withLibraryAndDllSibling("lib").assertNotALibrary("lib"); // lib.dll, non-library

        // ./ or ../ in paths
        withLibraryAndDllSibling("lib.dll").assertLoad("././lib.dll");
        {
            Context context = withLibraryAndDllSibling("lib.dll");
            context.assertLoad("../" + context.dirPath.getFileName() + "/lib.dll");
        }
    }

    private static void testWindowsSymlinks() throws IOException {
        Context.create()
                .createLibrary("lib.dll")
                .createNonLibrary("nonlib")
                .link("lib", "nonlib")
                .assertLoad("lib"); // loads lib.dll

        // Like the platform agnostic symlink tests, but we give "source" rather than "source.dll"
        withLibrarySymlinkAndDllSibling("source.dll", "target.dll").assertLoad("source");
        // JDK-8348828
        withLibrarySymlinkAndDllSibling("source.dll", "target").assertLoad("source");

        // Load source.dll directly, or as "source".
        withLibrarySymlinkAndDllSibling("source", "target.dll").assertNotALibrary("source.dll");
        withLibrarySymlinkAndDllSibling("source", "target.dll").assertNotALibrary("source");
        withLibrarySymlinkAndDllSibling("source", "target").assertNotALibrary("source.dll");
        withLibrarySymlinkAndDllSibling("source", "target").assertNotALibrary("source");

        // source -> target.dll, and source.dll is a separate library
        {
            Context context = Context.create();
            context.createLibrary("target.dll")
                    .assertLoad("target.dll"); // loads target.dll
            context.link("source", "target.dll")
                    .createLibrary("source.dll")
                    .assertLoad("source"); // loads source.dll
        }
    }

    private static void testWindowsDeduplicate() throws IOException {
        // Two ways to refer to the same regular file - it only gets loaded once
        {
            Context context = withLibraryAndDllSibling("lib.dll");
            context.assertLoad("lib.dll");
            // already loaded
            context.assertNoLoad("lib");
        }

        // Two symlinks pointing to the same library
        {
            Context context = withLibrarySymlinkAndDllSibling("source1.dll", "lib")
                    .link("source2.dll", "lib")
                    .createNonLibrary("source2");
            context.assertLoad("source2"); // loads lib (via link from source2.dll)
            // lib was already loaded, we don't re-load it via symlink from source1.dll.
            context.assertNoLoad("source1");
        }
    }


    static final class Context {
        final Path dirPath;

        Context(Path dirPath) {
            this.dirPath = dirPath;
        }

        void assertLoad(String file) {
            assertLibraryLoadedCount(1, file);
        }

        void assertNoLoad(String file) {
            assertLibraryLoadedCount(0, file);
        }

        void assertLibraryDoesNotExist(String file) {
            try {
                assertLibraryLoadedCount(0, file);
                fail();
            } catch (UnsatisfiedLinkError e) {
                String msg = e.getMessage();
                assertTrue(msg.contains("Can't load library: "), "Unexpected message: " + msg);
            }
        }

        void assertNotALibrary(String file) {
            try {
                assertLibraryLoadedCount(0, file);
                fail();
            } catch (UnsatisfiedLinkError e) {
                String msg = e.getMessage();
                assertFalse(msg.contains("Can't load library"), "Unexpected message: " + msg);
            }
        }

        static Context create() throws IOException {
            int count = contextCount++;
            Path dirPath = workingDirectory.resolve("LoadLibrarySymlinks-" + count);
            Files.createDirectory(dirPath);
            return new Context(dirPath);
        }

        Context createLibrary(String file) throws IOException {
            Files.copy(testNativeLibraryPath, path(file));
            return this;
        }

        Context createNonLibrary(String file) throws IOException {
            Files.writeString(path(file), "non-library file for test");
            return this;
        }

        Context link(String source, String target) throws IOException {
            Path s = path(source), t = path(target);
            try {
                Files.createSymbolicLink(s, t);
            } catch (AccessDeniedException e) {
                if (isWindows()) {
                    // This can happen on Windows when we don't have admin rights - skip the test
                    throw new SkippedException("Failed to create a symlink " + s + " -> " + t, e);
                } else {
                    throw e;
                }
            }
            return this;
        }

        private void assertLibraryLoadedCount(int expectedCount, String file) {
            String pathString = path(file).toString();
            int previousCount = libraryLoadedCount;
            System.load(pathString);
            int actualCount = libraryLoadedCount - previousCount;
            assertEquals(expectedCount, actualCount, "native library loads: " + file);
        }

        Path path(String file) {
            return dirPath.resolve(file);
        }
    }
}
