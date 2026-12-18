package vn.iot26.indoor;
import org.json.JSONArray;
import org.json.JSONObject;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.TimeZone;

public final class MobileEvent {
    public static String iso(long time) {
        SimpleDateFormat format=new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss.SSS'Z'",Locale.US);
        format.setTimeZone(TimeZone.getTimeZone("UTC"));return format.format(new Date(time));
    }
    private static Object nullable(Object value) { return value==null?JSONObject.NULL:value; }
    public static JSONObject create(FingerprintEngine.Snapshot s,String scanner,String event,long utc) throws Exception {
        JSONObject frame=new JSONObject().put("scanner_id",scanner).put("client_event_id",event)
                .put("recorded_at",iso(utc)).put("window_ms",s.windowMs).put("source","android")
                .put("position_available",s.available).put("x_m",s.available?s.x:JSONObject.NULL)
                .put("y_m",s.available?s.y:JSONObject.NULL).put("zone",s.available?s.zone():JSONObject.NULL)
                .put("position_method",s.room?FingerprintEngine.ROOM_METHOD:FingerprintEngine.METHOD).put("model_id",s.room?"room_4x4_v1":FingerprintEngine.MODEL_ID)
                .put("position_reason",s.available?JSONObject.NULL:s.reason);
        JSONArray nodes=new JSONArray();
        for (int i=0;i<3;i++) {
            frame.put("rssi_"+(i+1)+"_dbm",nullable(s.rssi[i]));
            frame.put("samples_"+(i+1),s.counts[i]);
            frame.put("distance_"+(i+1)+"_m",nullable(s.distance[i]));
            BeaconFrame b=s.frames[i];if (b==null) continue;
            boolean ok=(b.flags&1)!=0;
            Object value=!ok?JSONObject.NULL:b.sensorType==2?b.value/100.0:b.value;
            Object aux=!ok || b.sensorType==1?JSONObject.NULL:b.sensorType==2?((short)b.auxiliary)/100.0:b.auxiliary;
            nodes.put(new JSONObject().put("node_id",b.anchorId).put("device_name","I26_0"+b.anchorId)
                    .put("sensor_type",i==0?"lux":i==1?"temperature":"soil")
                    .put("client_event_id",event+":node:"+b.anchorId).put("recorded_at",iso(utc-s.sensorAgeMs[i]))
                    .put("seq",b.sequence).put("sensor_ok",ok).put("value",value).put("aux",aux)
                    .put("soil_do",i==2?((b.flags>>1)&1):JSONObject.NULL)
                    .put("sample_period_ms",b.sampleMs).put("adv_period_ms",b.advMs));
        }
        return new JSONObject().put("frame",frame).put("nodes",nodes);
    }
}
