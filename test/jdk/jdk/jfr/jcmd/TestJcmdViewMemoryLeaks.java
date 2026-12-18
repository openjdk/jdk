/*
 * @test
 * @summary Verify memory-leaks views emit samples without a preceding recording dump or stop
 * @requires vm.flagless
 * @requires vm.hasJFR
 * @library /test/lib /test/jdk
 * @modules jdk.jfr/jdk.jfr.internal.test
 * @run main/othervm -Xmx128m -XX:TLABSize=2k jdk.jfr.jcmd.TestJcmdViewMemoryLeaks memory-leaks-by-site TestJcmdViewMemoryLeaks.allocateRetained
 * @run main/othervm -Xmx128m -XX:TLABSize=2k jdk.jfr.jcmd.TestJcmdViewMemoryLeaks memory-leaks-by-class RetainedForView
 */

package jdk.jfr.jcmd;

import java.util.ArrayList;
import java.util.List;

import jdk.jfr.Recording;
import jdk.jfr.event.oldobject.OldObjects;
import jdk.jfr.internal.test.WhiteBox;
import jdk.test.lib.jfr.EventNames;
import jdk.test.lib.process.OutputAnalyzer;

public class TestJcmdViewMemoryLeaks {
    private static final List<RetainedForView[]> retained = new ArrayList<>(OldObjects.MIN_SIZE);

    private static class RetainedForView {
    }

    public static void main(String... args) throws Exception {
        boolean writeAll = WhiteBox.getWriteAllObjectSamples();
        WhiteBox.setWriteAllObjectSamples(true);
        try (Recording recording = new Recording()) {
            recording.setToDisk(true);
            recording.enable(EventNames.OldObjectSample).withStackTrace().with("cutoff", "0 ns");
            recording.start();
            while (true) {
                allocateRetained();
                OutputAnalyzer output = JcmdHelper.jcmd("JFR.view", args[0], "width=300");
                if (output.contains(args[1])) {
                    return;
                }
                System.out.println("No retained allocation found in " + args[0] + "; retrying");
            }
        } finally {
            WhiteBox.setWriteAllObjectSamples(writeAll);
        }
    }

    private static void allocateRetained() {
        retained.clear();
        for (int index = 0; index < OldObjects.MIN_SIZE; index++) {
            retained.add(new RetainedForView[0]);
        }
    }
}
