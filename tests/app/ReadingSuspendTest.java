package io.github.go7_lineage.einkshim;

import java.util.Set;
import java.util.TreeSet;

public final class ReadingSuspendTest {
    private static int checks;
    private static int failures;

    private ReadingSuspendTest() {
    }

    private static void expect(boolean ok, String what) {
        checks++;
        if (!ok) {
            failures++;
            System.out.println("FAIL " + what);
        }
    }

    private static Set<String> set(String... names) {
        Set<String> s = new TreeSet<>();
        for (String n : names) s.add(n);
        return s;
    }

    public static void main(String[] args) {
        String[] defaults = { "org.koreader.launcher" };
        expect(ReadingSuspend.packages(null, defaults).equals(set("org.koreader.launcher")),
                "unset uses the default list");
        expect(ReadingSuspend.packages(null, null).isEmpty(), "unset without a default list is empty");
        expect(ReadingSuspend.packages("", defaults).isEmpty(), "an empty setting is off");
        expect(ReadingSuspend.packages(" b.app, a.app,,a.app ", defaults).equals(set("a.app", "b.app")),
                "a list is trimmed, deduplicated and empty entries dropped");
        expect(ReadingSuspend.join(set("b.app", "a.app")).equals("a.app,b.app"), "join sorts");
        expect(ReadingSuspend.join(set()).equals(""), "no packages join to an empty string (off)");
        Set<String> on = ReadingSuspend.with(set("a.app"), "b.app", true);
        expect(on.equals(set("a.app", "b.app")), "switching an app on adds it");
        expect(ReadingSuspend.with(on, "a.app", false).equals(set("b.app")), "switching an app off removes it");
        expect(on.equals(set("a.app", "b.app")), "with() leaves its input alone");
        expect(ReadingSuspend.packages(ReadingSuspend.join(on), defaults).equals(on), "join and packages round-trip");
        long[][] delays = { { 5000, 5000 }, { 1000, 2000 }, { 3000, 2000 }, { 4000, 5000 }, { 600000, 30000 },
            { 10000, 10000 } };
        for (long[] d : delays) {
            expect(ReadingSuspend.delay(d[0]) == d[1], "delay " + d[0] + " shows as " + d[1]);
        }
        expect(ReadingSuspend.DEFAULT_DELAY_MS == ReadingSuspend.delay(ReadingSuspend.DEFAULT_DELAY_MS),
                "the default delay is offered");
        System.out.println(checks + " checks, " + failures + " failed");
        System.exit(failures == 0 ? 0 : 1);
    }
}
