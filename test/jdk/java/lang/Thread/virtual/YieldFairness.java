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
 * @bug 8398545
 * @summary Test Thread.yield fairness, printing a fairness measure
 * @run main ${test.main.class}
 */

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Phaser;
import java.util.concurrent.StructuredTaskScope;
import java.util.stream.IntStream;

/**
 * Executes tasks that alternate between CPU work and Thread.yield. Samples progress
 * and computes a fairness measure (https://en.wikipedia.org/wiki/Fairness_measure).
 */
public class YieldFairness {

    // number of tasks to execute concurrently
    private static final int TASK_COUNT = Runtime.getRuntime().availableProcessors() * 4;

    // number of times each task yields
    private static final int YIELD_COUNT = 20_000;

    /**
     * Track a task's completed yields, finish time, and last computation result.
     */
    private static class Task {
        volatile int yieldCount;
        long finishTime;
        long result;
    }

    /**
     * Elapsed time and the fairness index across all tasks at one sampling point.
     */
    private record Sample(long elapsedNanos, double fairnessIndex) {}

    public static void main(String[] args) throws Exception {
        List<Task> tasks = new ArrayList<>();
        List<Sample> samples = new ArrayList<>();
        long startTime;

        try (var scope = StructuredTaskScope.<Void>open()) {
            Phaser phaser = new Phaser(TASK_COUNT + 1);

            // Fork tasks that wait at the ready and start barrier, then
            // alternate CPU work with yielding
            IntStream.range(0, TASK_COUNT).forEach(i -> {
                var task = new Task();
                scope.fork(() -> {
                    try {
                        phaser.arriveAndAwaitAdvance();   // ready barrier
                        phaser.arriveAndAwaitAdvance();   // start barrier
                        long value = i + 1;
                        for (int yc = 1; yc <= YIELD_COUNT; yc++) {
                            value = consumeCpu(value);
                            Thread.yield();
                            task.yieldCount = yc;
                        }
                        task.result = value;
                        task.finishTime = System.nanoTime(); // happens-before join returns
                    } finally {
                        phaser.arriveAndDeregister();
                    }
                });
                tasks.add(task);
            });

            IO.println("Awaiting all tasks to be ready to start ...");
            phaser.arriveAndAwaitAdvance();

            IO.println("Running ...");
            startTime = System.nanoTime();
            phaser.arriveAndAwaitAdvance();

            // Sample tasks every ~1ms until the last task deregisters
            int phase = phaser.arriveAndDeregister();
            while (phaser.getPhase() == phase) {
                Sample sample = sample(tasks, startTime);
                if (sample != null) {
                    samples.add(sample);
                }
                Thread.sleep(1);
            }
            samples.add(sample(tasks, startTime));

            scope.join(); // throws if any subtask fails
        }

        // Find the elapsed time from measurement start until the last task finishes
        long lastFinishElapsed = 0;
        long totalResult = 0;
        for (Task task : tasks) {
            lastFinishElapsed = Math.max(lastFinishElapsed, task.finishTime - startTime);
            totalResult += task.result;
        }
        IO.println("Samples = " + samples.size() + ", totalResult = " + totalResult);

        // Integrate the sampled fairness index over time using the trapezoidal rule
        double area = 0.0d;
        long duration = 0;
        Sample previous = null;
        for (Sample sample : samples) {
            long time = Math.min(sample.elapsedNanos(), lastFinishElapsed);
            if (previous != null) {
                long interval = time - previous.elapsedNanos();
                area += interval * (previous.fairnessIndex() + sample.fairnessIndex()) / 2;
                duration += interval;
            }
            previous = new Sample(time, sample.fairnessIndex());
        }

        double fairnessIndex = (duration != 0) ? area / duration : Double.NaN;
        IO.println("Fairness index = " + fairnessIndex);
    }

    /**
     * Capture the elapsed time and fairness index from each task's yield count.
     * Return null if all counts are zero. Counts are read sequentially while tasks
     * execute so it's just an approximate snapshot.
     */
    private static Sample sample(List<Task> tasks, long startTime) {
        long elapsed = System.nanoTime() - startTime;
        double sum = 0;
        double squares = 0;
        for (Task task : tasks) {
            int yieldCount = task.yieldCount;
            sum += yieldCount;
            squares += (double) yieldCount * yieldCount;
        }
        if (squares != 0.0) {
            double fairnessIndex = sum * sum / (tasks.size() * squares);
            return new Sample(elapsed, fairnessIndex);
        } else {
            return null;
        }
    }

    /**
     * Do a fixed number of arithmetic iterations to simulate CPU work between yields.
     */
    private static long consumeCpu(long value) {
        for (int i = 0; i < 10_000; i++) {
            value ^= value << 13;
            value ^= value >>> 7;
            value ^= value << 17;
        }
        return value;
    }
}
