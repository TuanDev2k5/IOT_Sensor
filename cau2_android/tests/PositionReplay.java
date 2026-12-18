package vn.iot26.indoor;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

/** Offline five-second median replay through the actual app estimator and filter. */
public final class PositionReplay {
    private static BeaconFrame frame(int id) {
        int value=id==3?2400:100;
        return BeaconFrame.parse(new byte[]{3,(byte)id,(byte)id,1,0,1,0,0,(byte)(value>>8),(byte)value,0,0,3,(byte)232,0,(byte)200});
    }
    public static void main(String[] args) throws Exception {
        BufferedReader reader=new BufferedReader(new InputStreamReader(System.in,StandardCharsets.UTF_8));
        String line,lastLabel="";FingerprintEngine engine=null;
        System.out.println("case,time_ms,raw_x,raw_y,filtered_x,filtered_y");
        while ((line=reader.readLine())!=null) {
            String[] c=line.split(",");String label=c[0];long now=Long.parseLong(c[1]);
            if (!label.equals(lastLabel)) { engine=new FingerprintEngine();lastLabel=label; }
            Double[] radio={Double.valueOf(c[2]),Double.valueOf(c[3]),Double.valueOf(c[4])};
            if (Double.isNaN(radio[0])) {
                engine.snapshot(now);System.out.println(label+","+now+",NaN,NaN,NaN,NaN");continue;
            }
            // Four new observations reproduce each integer/half-integer median.
            // Their timestamps exclude previous-window samples at the boundary.
            for (int id=1;id<=3;id++) for (int j=0;j<4;j++)
                engine.add(frame(id),(int)(j<2?Math.floor(radio[id-1]):Math.ceil(radio[id-1])),now-4+j);
            double[] raw=FingerprintEngine.locate(radio);
            FingerprintEngine.Snapshot s=engine.snapshot(now);
            if (!s.available) throw new IllegalStateException("Replay lost complete window");
            System.out.printf(Locale.US,"%s,%d,%.12f,%.12f,%.12f,%.12f%n",label,now,raw[0],raw[1],s.x,s.y);
        }
    }
}
