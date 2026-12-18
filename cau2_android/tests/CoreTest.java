package vn.iot26.indoor;

public final class CoreTest {
    private static int checks;
    private static void check(boolean condition, String label) {
        checks++;
        if (!condition) throw new AssertionError(label);
    }
    private static PositionEngine.Anchor[] anchors(double width, double height) {
        return new PositionEngine.Anchor[] {
            new PositionEngine.Anchor(1, "", 0, 0, -59, 2),
            new PositionEngine.Anchor(2, "", width, 0, -59, 2),
            new PositionEngine.Anchor(3, "", 0, height, -59, 2)
        };
    }
    private static void samples(PositionEngine.Anchor[] anchors, double x, double y, long time) {
        for (PositionEngine.Anchor a : anchors) {
            double distance = Math.hypot(x-a.x, y-a.y);
            int rssi = (int)Math.round(a.rssi1m - 10*a.pathLoss*Math.log10(distance));
            for (int i = 0; i < 5; i++) a.add(rssi, time+i);
        }
    }
    public static void main(String[] args) {
        check(BeaconFrame.parse(null) == null, "null packet");
        check(BeaconFrame.parse(new byte[]{2}) == null, "truncated packet");
        check(BeaconFrame.parse(new byte[40]) == null, "unknown version");
        byte[] old = {2, (byte)0x83, 1, (byte)0x81, (byte)0xff, (byte)0x9c, 10, (byte)0xfc, 10, 2, (byte)255};
        BeaconFrame frame = BeaconFrame.parse(old);
        check(frame != null && frame.value == 385 && frame.auxiliary == -100, "v2 endian and negative temperature");
        check(frame.sequence == 255 && frame.anchorId == 0 && frame.sampleMs == 1000, "v2 metadata");
        check(frame.describe().contains("-1.00"), "v2 signed temperature display");
        byte[] next = {3, 2, 2, 1, 1, 0, 0, 1, (byte)0x86, (byte)0xa0, 10, (byte)0xfc, 3, (byte)0xe8, 0, (byte)200};
        frame = BeaconFrame.parse(next);
        check(frame != null && frame.value == 100000 && frame.sequence == 256, "v3 1000 C avoids int16 overflow");
        check(frame.describe().contains("1000.00"), "v3 full temperature range");
        next[6] = (byte)255; next[7] = (byte)255; next[8] = (byte)255; next[9] = (byte)156;
        check(BeaconFrame.parse(next).value == -100, "v3 int32 sign");
        next[1] = 0; check(BeaconFrame.parse(next) == null, "reject reserved anchor id");
        next[1] = 3; next[2] = 3; next[6] = next[7] = 0; next[8] = 8; next[9] = 0; next[3] = 3;
        check(BeaconFrame.parse(next).describe().contains("ADC=2048"), "soil ADC decode");
        next[3] = 0; check(BeaconFrame.parse(next).describe().contains("lỗi"), "sensor invalid flag");
        PositionEngine.Anchor[] a = anchors(6, 4);
        check(!PositionEngine.locate(a, 6, 4, 100).available, "no fabricated location before scans");
        samples(a, 2, 1.5, 100);
        PositionEngine.Result r = PositionEngine.locate(a, 6, 4, 110);
        check(r.available && Math.hypot(r.x-2, r.y-1.5) < 0.35, "synthetic geometry with quantized RSSI");
        check(!PositionEngine.locate(a, 6, 4, 6000).available, "stale anchors rejected");
        a[0].add(-50, 7000);
        check(!a[0].fresh(7000), "reacquisition needs three new samples");
        a = anchors(3, 1); samples(a, 1.2, 0.5, 100);
        r = PositionEngine.locate(a, 3, 1, 110);
        check(r.available && Math.hypot(r.x-1.2, r.y-0.5) < 0.3, "desk map 3 x 1 m synthetic only");
        a[2] = new PositionEngine.Anchor(3, "", 1.5, 0, -59, 2); samples(a, 1, .5, 200);
        check(!PositionEngine.locate(a, 3, 1, 210).available, "collinear anchors rejected");
        a = anchors(3, 1); samples(a, 1, .5, 100);
        double before = a[0].rssi(); a[0].add(-10, 110);
        check(Math.abs(before-a[0].rssi()) < 1, "median rejects single RSSI spike");
        a[0].add(127, 120); check(a[0].rssi() == before, "invalid RSSI rejected");
        for (PositionEngine.Anchor item : a) item.reset();
        check(!PositionEngine.locate(a, 3, 1, 120).available, "reset clears position");
        a = anchors(3, 1); for (PositionEngine.Anchor item : a) for(int i=0;i<5;i++) item.add(-110, 100+i);
        check(!PositionEngine.locate(a, 3, 1, 110).available, "inconsistent ranges rejected");
        check(!PositionEngine.locate(a, Double.NaN, 1, 110).available, "NaN room dimensions rejected");
        PositionEngine.Anchor slow = new PositionEngine.Anchor(1, "", 0, 0, -59, 2);
        slow.add(-59, 100); slow.add(-59, 4100); slow.add(-59, 8100);
        check(!slow.fresh(8100), "three samples must actually fall in five-second window");
        System.out.println("CAU2_CORE_OK: " + checks + " checks (synthetic data, not physical accuracy)");
    }
}
