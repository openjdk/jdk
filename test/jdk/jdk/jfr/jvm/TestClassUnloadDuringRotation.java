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

package jdk.jfr.jvm;

import java.io.IOException;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.Duration;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

import jdk.jfr.Event;
import jdk.jfr.EventType;
import jdk.jfr.FlightRecorder;
import jdk.jfr.Name;
import jdk.jfr.Recording;
import jdk.jfr.consumer.RecordedClass;
import jdk.jfr.consumer.RecordedClassLoader;
import jdk.jfr.consumer.RecordedEvent;
import jdk.jfr.consumer.RecordedObject;
import jdk.jfr.consumer.RecordingFile;
import jdk.jfr.internal.StringPool;
import jdk.test.lib.Asserts;
import jdk.test.lib.Utils;
import jdk.test.lib.jfr.TestClassLoader;
import jdk.test.whitebox.WhiteBox;

/**
 * @test
 * @bug 8399474
 * @summary Class unloading during JFR rotation preserves the class and its loader in both chunks
 * @requires vm.hasJFR & vm.gc.Serial & vm.flagless
 * @library /test/lib /test/jdk
 * @modules jdk.jfr/jdk.jfr.internal:+open
 * @build jdk.jfr.event.runtime.TestClasses jdk.test.whitebox.WhiteBox
 * @run driver jdk.test.lib.helpers.ClassFileInstaller jdk.test.whitebox.WhiteBox
 * @run main/othervm -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI
 *                   -XX:+UseSerialGC -XX:+ClassUnloading jdk.jfr.jvm.TestClassUnloadDuringRotation single-field
 * @run main/othervm -Xbootclasspath/a:. -XX:+UnlockDiagnosticVMOptions -XX:+WhiteBoxAPI
 *                   -XX:+UseSerialGC -XX:+ClassUnloading jdk.jfr.jvm.TestClassUnloadDuringRotation two-field
 */
public class TestClassUnloadDuringRotation {
    private static final String CLASS_NAME = "jdk.jfr.event.runtime.TestClasses";
    private static final String UNLOAD = "jdk.ClassUnload";
    private static final WhiteBox WB = WhiteBox.getWhiteBox();

    static class PeriodicEvent extends Event { }

    @Name("test.ClassWitness")
    static class ClassWitness extends Event {
        Class<?> target;
    }

    @Name("test.ClassAndLoaderWitness")
    static class ClassAndLoaderWitness extends ClassWitness {
        Class<?> loaderType = TestClassLoader.class;
    }

    public static void main(String[] args) throws Exception {
        boolean withLoader = switch (args[0]) {
            case "single-field" -> false;
            case "two-field" -> true;
            default -> throw new IllegalArgumentException(args[0]);
        };
        var witnessType = withLoader ? ClassAndLoaderWitness.class : ClassWitness.class;
        VarHandle generation = MethodHandles.privateLookupIn(StringPool.class, MethodHandles.lookup())
            .findStaticVarHandle(StringPool.class, "generation", short.class);
        var periodicEntered = new CountDownLatch(1);
        var releasePeriodic = new CountDownLatch(1);
        var pausePeriodic = new FutureTask<Void>(() -> {
            periodicEntered.countDown();
            releasePeriodic.await();
            return null;
        });
        try (var recording = new Recording(); var boundary = new Recording()) {
            Path witnessChunk;
            Path unloadChunk;
            FlightRecorder.addPeriodicEvent(PeriodicEvent.class, pausePeriodic);
            try {
                recording.enable(PeriodicEvent.class).withPeriod(Duration.ofMillis(100));
                recording.enable(witnessType).withoutStackTrace();
                recording.enable(UNLOAD).withoutStackTrace();
                recording.start();

                // The periodic thread runs its flush after the callback returns.
                Asserts.assertTrue(periodicEntered.await(Utils.adjustTimeout(30_000), TimeUnit.MILLISECONDS),
                    "Timed out waiting for the periodic callback");

                witnessChunk = findNewChunk();
                // The only strong reference to the class after recordClass returns.
                var keepAlive = recordClass(withLoader);
                var rotate = new FutureTask<Void>(boundary::start, null);
                var rotator = Thread.ofPlatform().unstarted(rotate);
                WB.withJfrStringPoolBuffer(() -> {
                    short previous = (short) generation.getVolatile();
                    rotator.start();
                    // Rotation shifts the epoch, then drains the old string pool before write_type_set().
                    // Our lease keeps it there until the synchronous Serial full GC finishes.
                    Asserts.assertTrue(Utils.waitForCondition(
                        () -> (short) generation.getVolatile() != previous || rotate.isDone(),
                        Utils.adjustTimeout(30_000)), "Timed out waiting for the JFR epoch shift");
                    Asserts.assertFalse(rotate.isDone(), "Rotation finished while the buffer was leased");
                    keepAlive.set(null);
                    WB.fullGC();
                });
                rotate.get();
                // Stopping the boundary recording closes the unload chunk and opens another one.
                unloadChunk = findNewChunk(witnessChunk);
                boundary.stop();
            } finally {
                releasePeriodic.countDown();
                FlightRecorder.removePeriodicEvent(pausePeriodic);
            }
            pausePeriodic.get();

            var witness = onlyEvent(witnessChunk, EventType.getEventType(witnessType).getName());
            var unload = onlyEvent(unloadChunk, UNLOAD);
            var before = checkClass(witness, "target");
            if (withLoader) {
                RecordedClass loaderType = witness.getClass("loaderType");
                Asserts.assertNotNull(loaderType, "Witness loader type did not resolve in the closing chunk");
                Asserts.assertEQ(loaderType.getId(), before.getClassLoader().getType().getId(),
                    "Witness loader type differs from the defining loader's type");
            }
            var after = checkClass(unload, "unloadedClass");
            Asserts.assertEQ(before.getId(), after.getId(), "Class ID changed across rotation");
            var loader = after.getClassLoader();
            Asserts.assertEQ(before.getClassLoader().getId(), loader.getId(), "Defining loader ID changed");
            Asserts.assertEQ(before.getClassLoader().getType().getId(), loader.getType().getId(), "Loader class ID changed");
            RecordedClassLoader definingLoader = unload.getValue("definingClassLoader");
            Asserts.assertNotNull(definingLoader, "ClassUnload.definingClassLoader did not resolve");
            Asserts.assertEQ(definingLoader.getId(), loader.getId(), "Unexpected ClassUnload.definingClassLoader");
        }
    }

    private static AtomicReference<Class<?>> recordClass(boolean withLoader) throws ClassNotFoundException {
        var loader = new TestClassLoader();
        Class<?> target = loader.loadClass(CLASS_NAME);
        Asserts.assertTrue(target.getClassLoader() == loader, "Unexpected defining loader");
        var event = withLoader ? new ClassAndLoaderWitness() : new ClassWitness();
        event.target = target;
        event.commit();
        return new AtomicReference<>(target);
    }

    private static Path findNewChunk(Path... previousChunks) throws IOException {
        Path repository = Path.of(System.getProperty("jdk.jfr.repository"));
        var chunks = new ArrayList<Path>();
        try (var files = Files.newDirectoryStream(repository, "*.jfr")) {
            files.forEach(chunks::add);
        }
        chunks.removeAll(List.of(previousChunks));
        Asserts.assertEQ(chunks.size(), 1, "Expected one new chunk in " + repository + ", found " + chunks);
        return chunks.getFirst();
    }

    private static RecordedEvent onlyEvent(Path chunk, String eventName) throws Exception {
        List<RecordedEvent> matches = RecordingFile.readAllEvents(chunk).stream()
            .filter(e -> e.getEventType().getName().equals(eventName))
            .filter(e -> {
                if (!eventName.equals(UNLOAD)) {
                    return true;
                }
                RecordedClassLoader loader = e.getValue("definingClassLoader");
                RecordedClass target = e.getClass("unloadedClass");
                return (loader != null && TestClassLoader.CLASS_LOADER_NAME.equals(loader.getName())) ||
                    (target != null && CLASS_NAME.equals(target.getName()));
            }).toList();
        Asserts.assertEQ(matches.size(), 1, "Expected one matching " + eventName + " in " + chunk);
        return matches.getFirst();
    }

    private static RecordedClass checkClass(RecordedEvent event, String field) {
        String path = event.getEventType().getName() + "." + field;
        RecordedClass type = event.getClass(field);
        Asserts.assertNotNull(type, path + " did not resolve in its own chunk");
        Asserts.assertEQ(type.getName(), CLASS_NAME, path);
        var loader = type.getClassLoader();
        Asserts.assertNotNull(loader, path + " has no defining loader");
        Asserts.assertEQ(loader.getName(), TestClassLoader.CLASS_LOADER_NAME, path);
        Asserts.assertNotNull(loader.getType(), path + " has no loader type");
        Asserts.assertEQ(loader.getType().getName(), TestClassLoader.class.getName(), path);
        var appLoader = loader.getType().getClassLoader();
        Asserts.assertNotNull(appLoader, path + " is missing the defining loader of TestClassLoader");
        Asserts.assertNotNull(appLoader.getType(), path + " is missing the application loader class");
        Asserts.assertEQ(appLoader.getType().getName(), TestClassLoader.class.getClassLoader().getClass().getName(), path);
        var bootstrapLoader = appLoader.getType().getClassLoader();
        Asserts.assertNotNull(bootstrapLoader, path + " is missing the bootstrap loader");
        Asserts.assertEQ(bootstrapLoader.getName(), "bootstrap", path + " has the wrong bootstrap loader name");

        for (var klass : List.of(type, loader.getType(), appLoader.getType())) {
            String name = klass.getName();
            RecordedObject pkg = klass.getValue("package");
            Asserts.assertNotNull(pkg, "Missing package for " + name + " in " + path);
            RecordedObject module = pkg.getValue("module");
            Asserts.assertNotNull(module, "Missing module for " + name + " in " + path);
            RecordedClassLoader moduleLoader = module.getValue("classLoader");
            Asserts.assertNotNull(moduleLoader, "Missing module loader for " + name + " in " + path);
            Asserts.assertEQ(moduleLoader.getId(), klass.getClassLoader().getId(), "Wrong module loader for " + name);
        }
        return type;
    }
}
