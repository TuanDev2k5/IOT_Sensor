package vn.iot26.indoor;

import java.util.Locale;

/** Input is Android getManufacturerSpecificData(0x02ff), WITHOUT company ID. */
public final class BeaconFrame {
    public final int version, anchorId, sensorType, flags, sequence;
    public final long value;
    public final int auxiliary, sampleMs, advMs;

    private BeaconFrame(int version, int anchorId, int sensorType, int flags,
                        int sequence, long value, int auxiliary, int sampleMs, int advMs) {
        this.version = version; this.anchorId = anchorId; this.sensorType = sensorType;
        this.flags = flags; this.sequence = sequence; this.value = value;
        this.auxiliary = auxiliary; this.sampleMs = sampleMs; this.advMs = advMs;
    }

    public static BeaconFrame parse(byte[] b) {
        if (b == null || b.length == 0) return null;
        int version = b[0] & 255;
        if (version == 2 && b.length == 11) {
            return new BeaconFrame(2, 0, 0, b[1] & 255, b[10] & 255,
                    u16(b, 2), (short) u16(b, 4), (b[8] & 255) * 100, (b[9] & 255) * 100);
        }
        // Current Cau 2 firmware: exactly 16 bytes after company ID.
        if (version == 3 && b.length == 16 && (b[1] & 255) > 0
                && (b[1] & 255) <= 3 && (b[2] & 255) == (b[1] & 255)
                && ((b[3] & 255) & ~3) == 0) {
            int value = ((b[6] & 255) << 24) | ((b[7] & 255) << 16)
                    | ((b[8] & 255) << 8) | (b[9] & 255);
            if (u16(b,12)<200 || u16(b,12)>10000 || u16(b,14)<100 || u16(b,14)>10000) return null;
            if ((b[3]&1)!=0 && ((b[2]==1 && (value<0 || value>65535))
                    || (b[2]==2 && (value < -20000 || value>135000))
                    || (b[2]==3 && (value<0 || value>4095)))) return null;
            return new BeaconFrame(3, b[1] & 255, b[2] & 255, b[3] & 255,
                    u16(b, 4), value, u16(b, 10), u16(b, 12), u16(b, 14));
        }
        return null;
    }

    private static int u16(byte[] b, int i) { return ((b[i] & 255) << 8) | (b[i + 1] & 255); }

    public String describe() {
        if (version == 2) {
            String lux = (flags & 1) != 0 ? value + " lx" : "Lux lỗi/tắt";
            String temp = (flags & 2) != 0
                    ? String.format(Locale.US, "%.2f °C", auxiliary / 100.0) : "S2 lỗi/tắt";
            return "v2 • " + lux + " • " + temp + " • seq=" + sequence;
        }
        if ((flags & 1) == 0) return "v3 • cảm biến lỗi/tắt • seq=" + sequence;
        if (sensorType == 1) return value + " lx";
        if (sensorType == 2) return String.format(Locale.US, "%.2f °C • CJ %.2f °C",
                value / 100.0, ((short) auxiliary) / 100.0);
        return "Đất: ADC=" + value + " • " + auxiliary + " mV • DO=" + ((flags >> 1) & 1);
    }
}
