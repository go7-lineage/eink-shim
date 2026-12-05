package io.github.go7_lineage.einkshim;

public final class FrameRateTest {
    private FrameRateTest() {
    }

    public static void main(String[] args) {
        int failures = 0;
        String[] slow = { "normal", "regal", "night", "", "unknown" };
        for (String mode : slow) {
            if (FrameRate.cap(mode) != 20f) {
                failures++;
                System.out.println("FAIL " + mode + " is not limited to 20");
            }
        }
        if (FrameRate.cap("speed") != 0f) {
            failures++;
            System.out.println("FAIL speed is limited");
        }
        System.out.println((slow.length + 1) + " checks, " + failures + " failed");
        System.exit(failures == 0 ? 0 : 1);
    }
}
