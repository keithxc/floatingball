package com.keithxc.floatingball.core;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import com.keithxc.floatingball.home.Spring1D;
import com.keithxc.floatingball.orb.RadialFanLayout;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.junit.Test;

/**
 * Verifies Android Spring1D and RadialFanLayout against the shared cross-platform golden vectors
 * under ../spec/conformance/ that desktop CTest also verifies.
 */
public class SpecConformanceTest {
    private static Path findSpecDir() {
        Path p = Paths.get("../spec/conformance").toAbsolutePath().normalize();
        if (Files.isDirectory(p)) return p;
        return Paths.get("spec/conformance").toAbsolutePath().normalize();
    }

    private static List<String> extractObjects(String json) {
        int start = json.indexOf("\"cases\"");
        int arrStart = json.indexOf('[', start);
        List<String> objs = new ArrayList<>();
        int depth = 0;
        int objStart = -1;
        for (int i = arrStart; i < json.length(); i++) {
            char ch = json.charAt(i);
            if (ch == '{') {
                if (depth == 0) objStart = i;
                depth++;
            } else if (ch == '}') {
                depth--;
                if (depth == 0 && objStart >= 0) {
                    objs.add(json.substring(objStart, i + 1));
                    objStart = -1;
                }
            }
        }
        return objs;
    }

    private static double num(String obj, String key) {
        Matcher m = Pattern.compile("\"" + key + "\"\\s*:\\s*(-?\\d+(?:\\.\\d+)?)").matcher(obj);
        assertTrue("Missing numeric key: " + key, m.find());
        return Double.parseDouble(m.group(1));
    }

    private static boolean bool(String obj, String key) {
        Matcher m = Pattern.compile("\"" + key + "\"\\s*:\\s*(true|false)").matcher(obj);
        assertTrue("Missing bool key: " + key, m.find());
        return Boolean.parseBoolean(m.group(1));
    }

    @Test public void spring1DMatchesSharedGoldenVectors() throws Exception {
        String json = Files.readString(findSpecDir().resolve("spring1d_vectors.json"), StandardCharsets.UTF_8);
        List<String> cases = extractObjects(json);
        assertTrue("Expected spring1d test cases", cases.size() >= 3);
        for (String c : cases) {
            Spring1D s = new Spring1D((float) num(c, "initial"), (float) num(c, "stiffness"), (float) num(c, "damping"));
            s.target = (float) num(c, "target");
            float dt = (float) num(c, "dtSec");
            int steps = (int) Math.round(num(c, "steps"));
            boolean running = false;
            for (int i = 0; i < steps; i++) {
                running = s.step(dt, 0.002f, 0.01f);
            }
            assertEquals("Spring trajectory mismatch: " + c, num(c, "expectedValue"), s.value, 0.01);
            assertEquals("Spring running flag mismatch: " + c, bool(c, "expectedStillRunning"), running);
        }
    }

    @Test public void radialFanMatchesSharedGoldenVectors() throws Exception {
        String json = Files.readString(findSpecDir().resolve("radial_fan_vectors.json"), StandardCharsets.UTF_8);
        List<String> cases = extractObjects(json);
        assertTrue("Expected radial fan test cases", cases.size() >= 2);
        for (String c : cases) {
            int outerCount = (int) Math.round(num(c, "outerCount"));
            List<RadialFanLayout.SlotSpec> outer = new ArrayList<>();
            for (int i = 0; i < outerCount; i++) {
                int ring = i < FbSpecGen.FAN_RING1_CAPACITY ? RadialFanLayout.RING_OUTER : RadialFanLayout.RING_OUTER_2;
                outer.add(new RadialFanLayout.SlotSpec(ring, "app:p" + i, "App" + i, FbSpecGen.COLOR_ACCENT_CYAN, "p" + i));
            }
            RadialFanLayout.LayoutResult layout = RadialFanLayout.compute(
                (float) num(c, "anchorX"), (float) num(c, "anchorY"),
                (float) num(c, "screenW"), (float) num(c, "screenH"),
                (float) num(c, "safeTop"), (float) num(c, "safeBottom"),
                (float) num(c, "density"), bool(c, "leftEdge"),
                RadialFanLayout.defaultInnerSpecs(), outer
            );
            assertEquals((int) Math.round(num(c, "expectedTotalSlots")), layout.slots.size());
            assertEquals(bool(c, "expectedHasOuter1"), layout.hasOuterRing);
            assertEquals(bool(c, "expectedHasOuter2"), layout.hasOuter2Ring);
        }
    }
}
