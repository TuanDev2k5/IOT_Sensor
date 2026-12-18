package vn.iot26.indoor;
import org.junit.Test;
import org.json.JSONObject;
import org.json.JSONArray;
import java.net.URI;
import static org.junit.Assert.*;

public class MobileContractTest {
    @Test public void reconnectBatchIncludesLatestObservationBeforeOfflineHistory() throws Exception {
        JSONArray queue=new JSONArray();for(int i=0;i<50;i++) queue.put(new JSONObject().put("event",i));
        JSONArray batch=CloudUploader.latestBatch(queue);
        assertEquals(20,batch.length());assertEquals(49,batch.getJSONObject(19).getInt("event"));
        assertEquals("Selecting a batch must not delete unacknowledged history",50,queue.length());
    }
    static BeaconFrame frame(int id,int value,int aux,int flags) {
        byte[] b={3,(byte)id,(byte)id,(byte)flags,0,42,(byte)(value>>24),(byte)(value>>16),(byte)(value>>8),(byte)value,(byte)(aux>>8),(byte)aux,3,(byte)232,0,(byte)200};
        return BeaconFrame.parse(b);
    }
    @Test public void heldOutCenterAndReferencesMatchMeasuredModel() {
        double[] center=FingerprintEngine.locate(new Double[]{-56.,-64.,-62.});
        assertEquals(1.330877289566218,center[0],1e-10);
        assertEquals(.4399446325538368,center[1],1e-10);
        for(double[] r:FingerprintEngine.REFERENCES) {
            double[] p=FingerprintEngine.locate(new Double[]{r[2],r[3],r[4]});
            assertEquals(r[0],p[0],1e-12);assertEquals(r[1],p[1],1e-12);
        }
    }
    @Test public void sameWindowCountsAndReacquisition() {
        FingerprintEngine e=new FingerprintEngine();
        for(int id=1;id<=3;id++) for(int i=0;i<3;i++) e.add(frame(id,id==3?2400:100,0,1),-60,100+i);
        assertTrue(e.snapshot(110).available);
        e.add(frame(1,100,0,1),-60,102);
        assertEquals(3,e.snapshot(110).counts[0]);
        assertFalse(e.snapshot(6000).available);
        for(int id=1;id<=3;id++) e.add(frame(id,100,0,1),-60,7000);
        assertFalse(e.snapshot(7000).available);
        for(int id=1;id<=3;id++) { e.add(frame(id,100,0,1),-60,7001);e.add(frame(id,100,0,1),-60,7002); }
        assertTrue(e.snapshot(7003).available);
        e.reset();assertFalse(e.snapshot(7004).available);
    }
    @Test public void serializesUnitsSignsFaultsAndActualObservationTime() throws Exception {
        FingerprintEngine e=new FingerprintEngine();
        for(int i=0;i<3;i++) {
            e.add(frame(1,13,0,1),-56,100+i);
            e.add(frame(2,-1525,65036,1),-64,100+i);
            e.add(frame(3,2400,1934,3),-62,100+i);
        }
        long utc=java.time.Instant.parse("2026-12-13T06:59:59Z").toEpochMilli();
        JSONObject out=MobileEvent.create(e.snapshot(110),"phone_01","session:1",utc);
        java.nio.file.Path folder=java.nio.file.Paths.get(System.getProperty("iot.fixtureDir"));
        java.nio.file.Files.createDirectories(folder);
        java.nio.file.Files.write(folder.resolve("mobile-event.json"),out.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
        JSONObject f=out.getJSONObject("frame"),n=out.getJSONArray("nodes").getJSONObject(1);
        assertTrue(f.getBoolean("position_available"));assertEquals(3,f.getInt("samples_3"));
        assertEquals(-15.25,n.getDouble("value"),1e-9);assertEquals(-5,n.getDouble("aux"),1e-9);
        assertEquals(MobileEvent.iso(utc-8),n.getString("recorded_at"));
        JSONObject soil=out.getJSONArray("nodes").getJSONObject(2);
        assertEquals(2400,soil.getInt("value"));assertEquals(1,soil.getInt("soil_do"));
        assertEquals("session:1:node:3",soil.getString("client_event_id"));
        e.add(frame(2,0,0,0),-64,111);
        n=MobileEvent.create(e.snapshot(112),"phone_01","session:2",utc).getJSONArray("nodes").getJSONObject(1);
        assertFalse(n.getBoolean("sensor_ok"));assertTrue(n.isNull("value"));assertTrue(n.isNull("aux"));
        e.reset();f=MobileEvent.create(e.snapshot(113),"phone_01","session:3",utc).getJSONObject("frame");
        assertFalse(f.getBoolean("position_available"));assertTrue(f.isNull("x_m"));assertTrue(f.isNull("rssi_3_dbm"));
    }
    @Test public void urlsAndRedirectsDoNotForwardUploadTokenToOtherHosts() throws Exception {
        String base="https://script.google.com/macros/s/TEST_ID/exec";
        assertEquals(base,GasEndpoint.normalize(base+"?view=cau2"));
        for(String bad:new String[]{"http://script.google.com/macros/s/x/exec","https://script.google.com.evil.example/macros/s/x/exec","https://script.google.com/macros/s/x/dev","https://me@script.google.com/macros/s/x/exec"}) {
            try {GasEndpoint.normalize(bad);fail(bad);} catch(IllegalArgumentException expected) { }
        }
        URI from=new URI(base),content=new URI("https://script.googleusercontent.com/macros/echo?x=1");
        assertTrue(GasEndpoint.allowedRedirect(from,content,302));
        assertFalse(GasEndpoint.allowedRedirect(from,content,307));
        assertFalse(GasEndpoint.allowedRedirect(from,new URI("https://accounts.google.com/login"),302));
    }
}
