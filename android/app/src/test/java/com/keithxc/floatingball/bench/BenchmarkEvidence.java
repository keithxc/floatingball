package com.keithxc.floatingball.bench;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.time.Instant;
import java.util.Map;
import java.util.TreeMap;

/** Writes the four host measurements together, once per complete runner invocation. */
public final class BenchmarkEvidence {
    private static final Map<String, String> SECTIONS = new TreeMap<>();
    private static final String RUN = Instant.now() + " / JVM pid " + ProcessHandle.current().pid();
    private BenchmarkEvidence() { }

    public static synchronized void record(String name, String workload, String result) throws IOException {
        SECTIONS.put(name, "## " + name + "\n\n" + workload + "\n\n" + result + "\n\n");
        System.out.println("BENCH " + name + ": " + result);
        // Publish only a complete baseline from this JVM; concurrent invocations cannot mix sections.
        if (SECTIONS.isEmpty()) return;
        String report = "# FloatingBall JVM microbenchmark baseline\n\n"
            + "Reproduce: KEYDECK_BUILD_TASK=benchmark ./scripts/test-jvm.sh\n\n"
            + "Invocation: " + RUN + ".\n\n"
            + "JVM: " + System.getProperty("java.vm.name") + " " + System.getProperty("java.version")
            + "; host: " + System.getProperty("os.name") + " " + System.getProperty("os.arch") + ".\n\n"
            + "The search test checks a warmed mean below 1 ms per query on a prebuilt 10,000-app index. "
            + "Other timings are advisory. All wall-clock measurements include JIT, GC and host scheduling. "
            + "Android rendering, Binder and kernel input delivery require separate device measurements.\n\n"
            + String.join("", SECTIONS.values());
        String directory = System.getenv("MYGIT_EVIDENCE_DIR");
        if (directory == null || directory.isEmpty()) {
            throw new IOException("Runner must export MYGIT_EVIDENCE_DIR for JVM benchmark evidence");
        }
        Path output = Path.of(directory, "floatingball-android-jvm-bench.md");
        Files.createDirectories(output.getParent());
        Path staged = Files.createTempFile(output.getParent(), ".floatingball-android-jvm-bench-", ".md");
        try {
            Files.writeString(staged, report, StandardCharsets.UTF_8);
            Files.move(staged, output, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally { Files.deleteIfExists(staged); }
    }

    public static String timing(long nanos, long operations) {
        return String.format(java.util.Locale.ROOT, "%.3f ms total; %.1f ns/op (%d operations)",
            nanos / 1_000_000.0, (double) nanos / operations, operations);
    }
}
