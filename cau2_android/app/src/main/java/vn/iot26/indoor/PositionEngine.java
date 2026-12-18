package vn.iot26.indoor;

import java.util.Arrays;

/** Three-anchor 2D RSSI model. All times passed here must be monotonic. */
public final class PositionEngine {
    public static final long MAX_AGE_MS = 5000;
    public static final class Anchor {
        public final int id;
        public final String mac;
        public final double x, y, rssi1m, pathLoss;
        private final double[] window = new double[5];
        private final long[] sampleTimes = new long[5];
        private int count, cursor;
        private double filtered;
        private long lastMs;

        public Anchor(int id, String mac, double x, double y, double rssi1m, double pathLoss) {
            if (id < 1 || id > 255 || !Double.isFinite(x) || !Double.isFinite(y)
                    || !Double.isFinite(rssi1m) || rssi1m >= 0 || rssi1m < -127
                    || !Double.isFinite(pathLoss) || pathLoss < 1 || pathLoss > 6)
                throw new IllegalArgumentException("Anchor: ID 1..255, RSSI -127..-1, n 1..6, tọa độ hữu hạn.");
            this.id = id; this.mac = mac; this.x = x; this.y = y;
            this.rssi1m = rssi1m; this.pathLoss = pathLoss;
        }
        public void add(int rssi, long nowMs) {
            if (rssi >= 0 || rssi < -127) return;
            if (count > 0 && (nowMs - lastMs > MAX_AGE_MS || nowMs < lastMs)) reset();
            window[cursor] = rssi;
            sampleTimes[cursor] = nowMs;
            cursor = (cursor + 1) % window.length;
            count = Math.min(count + 1, window.length);
            double[] sorted = Arrays.copyOf(window, count);
            Arrays.sort(sorted);
            double median = sorted[count / 2];
            filtered = count == 1 ? median : 0.3 * median + 0.7 * filtered;
            lastMs = nowMs;
        }
        public void reset() { count = 0; cursor = 0; }
        public boolean fresh(long nowMs) {
            int freshCount = 0;
            for (int i = 0; i < count; i++)
                if (nowMs >= sampleTimes[i] && nowMs - sampleTimes[i] <= MAX_AGE_MS) freshCount++;
            return freshCount >= 3;
        }
        public double rssi() { return filtered; }
        public double distance() { return Math.pow(10, (rssi1m - filtered) / (10 * pathLoss)); }
    }
    public static final class Result {
        public final boolean available;
        public final double x, y, rmse;
        public final String reason;
        private Result(boolean ok, double x, double y, double rmse, String reason) {
            this.available = ok; this.x = x; this.y = y; this.rmse = rmse; this.reason = reason;
        }
    }
    private static Result missing(String reason) { return new Result(false, 0, 0, 0, reason); }

    public static Result locate(Anchor[] anchors, double width, double height, long nowMs) {
        if (!Double.isFinite(width) || !Double.isFinite(height) || width <= 0 || height <= 0
                || width > 100 || height > 100) return missing("Kích thước phòng không hợp lệ");
        if (anchors == null || anchors.length != 3) return missing("Cần đúng 3 mốc");
        for (Anchor a : anchors) {
            if (a == null || !a.fresh(nowMs)) return missing("Chờ đủ 3 mốc, mỗi mốc ≥3 mẫu trong 5 giây");
            if (a.x < 0 || a.x > width || a.y < 0 || a.y > height)
                return missing("Mốc nằm ngoài bản đồ");
        }
        Anchor a = anchors[0], b = anchors[1], c = anchors[2];
        double area2 = Math.abs((b.x-a.x)*(c.y-a.y) - (b.y-a.y)*(c.x-a.x));
        if (area2 < 0.05 * width * height) return missing("Ba mốc quá gần thẳng hàng");
        double[] ds = new double[3];
        for (int i = 0; i < 3; i++) ds[i] = anchors[i].distance();
        // Bounded weighted least squares: coarse grid followed by local refinement.
        // Avoids singular circle intersections and positions outside the configured map.
        double step = Math.max(0.25, Math.max(width, height) / 60);
        double bestX = 0, bestY = 0, bestCost = Double.POSITIVE_INFINITY;
        int nx = (int)Math.ceil(width / step), ny = (int)Math.ceil(height / step);
        for (int ix = 0; ix <= nx; ix++) for (int iy = 0; iy <= ny; iy++) {
            double x = Math.min(width, ix * step), y = Math.min(height, iy * step);
            double cost = cost(anchors, ds, x, y);
            if (cost < bestCost) { bestCost = cost; bestX = x; bestY = y; }
        }
        double fine = step / 10, centerX = bestX, centerY = bestY;
        for (int ix = -10; ix <= 10; ix++) for (int iy = -10; iy <= 10; iy++) {
            double x = Math.max(0, Math.min(width, centerX + ix * fine));
            double y = Math.max(0, Math.min(height, centerY + iy * fine));
            double cost = cost(anchors, ds, x, y);
            if (cost < bestCost) { bestCost = cost; bestX = x; bestY = y; }
        }
        double squared = 0, meanDistance = 0;
        for (int i = 0; i < 3; i++) {
            double error = Math.hypot(bestX-anchors[i].x, bestY-anchors[i].y) - ds[i];
            squared += error * error; meanDistance += ds[i] / 3;
        }
        double rmse = Math.sqrt(squared / 3);
        if (rmse > Math.max(1.5, 0.5 * meanDistance)) return missing("RSSI không nhất quán; cần hiệu chuẩn/đổi vị trí mốc");
        return new Result(true, bestX, bestY, rmse, "Vị trí tương đối từ RSSI");
    }
    private static double cost(Anchor[] anchors, double[] ds, double x, double y) {
        double sum = 0;
        for (int i = 0; i < 3; i++) {
            double e = Math.hypot(x-anchors[i].x, y-anchors[i].y) - ds[i];
            sum += e * e / Math.max(1, ds[i] * ds[i]);
        }
        return sum;
    }
}
