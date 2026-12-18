package vn.iot26.indoor;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.AtomicFile;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FileNotFoundException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.util.HashSet;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

/** Private durable queue, one network worker, checked acknowledgements, bounded batches. */
public final class CloudUploader {
    private static final Object DISK_LOCK=new Object();
    private static final int MAX_QUEUE=720;
    private final AtomicFile disk;
    private final SharedPreferences prefs;
    private final ScheduledExecutorService worker=Executors.newSingleThreadScheduledExecutor();
    private final AtomicBoolean wakeQueued=new AtomicBoolean();
    private volatile boolean closed;
    private volatile HttpURLConnection connection;
    public volatile String status="Chưa cấu hình gửi GAS";
    public CloudUploader(Context context) {
        disk=new AtomicFile(new File(context.getFilesDir(),"mobile_upload_queue.json"));
        prefs=context.getSharedPreferences("mobile",Context.MODE_PRIVATE);
        worker.scheduleWithFixedDelay(this::flush,1,5,TimeUnit.SECONDS);
    }
    private JSONArray load() throws Exception {
        try (InputStream in=disk.openRead()) { return new JSONArray(read(in,4*1024*1024)); }
        catch(FileNotFoundException missing) { return new JSONArray(); }
    }
    private void store(JSONArray array) throws Exception {
        FileOutputStream out=null;
        try { out=disk.startWrite();out.write(array.toString().getBytes(StandardCharsets.UTF_8));disk.finishWrite(out); }
        catch (Exception e) { if (out!=null) disk.failWrite(out);throw e; }
    }
    public int pending() {
        synchronized(DISK_LOCK) { try { return load().length(); } catch(Exception e) { status="Lỗi đọc hàng đợi trên máy";return -1; } }
    }
    public void enqueue(JSONObject event) {
        synchronized(DISK_LOCK) {
            try {
                JSONArray queue=load(),next=new JSONArray();
                int skip=queue.length()>=MAX_QUEUE?queue.length()-MAX_QUEUE+1:0;
                for (int i=skip;i<queue.length();i++) next.put(queue.get(i));
                next.put(event);store(next);
                if (skip>0) { int dropped=prefs.getInt("dropped",0)+skip;prefs.edit().putInt("dropped",dropped).apply();status="Hàng đợi đầy; đã bỏ "+dropped+" mẫu cũ"; }
            } catch(Exception e) { status="Không lưu được mẫu vào hàng đợi"; }
        }
    }
    public void sendNow() {
        if (!closed && wakeQueued.compareAndSet(false,true)) worker.execute(()-> {
            try { flush(); } finally { wakeQueued.set(false); }
        });
    }
    static JSONArray latestBatch(JSONArray all) throws Exception {
        // Reconnection should publish the current position before old offline history.
        JSONArray batch=new JSONArray();
        for(int i=Math.max(0,all.length()-20);i<all.length();i++) batch.put(all.get(i));
        return batch;
    }
    private void flush() {
        if (closed) return;
        String url=prefs.getString("gas_url","");String token=prefs.getString("upload_token","");
        if (url.isEmpty() || token.length()<24) { status="Chưa cấu hình URL GAS / mã gửi";return; }
        try {
            JSONArray batch;
            synchronized(DISK_LOCK) { batch=latestBatch(load()); }
            if (batch.length()==0) return;
            String payload=new JSONObject().put("api_version",1).put("upload_token",token).put("events",batch).toString();
            JSONObject reply=new JSONObject(request(GasEndpoint.normalize(url),payload));
            if (!reply.optBoolean("ok")) { status="GAS: "+reply.optString("error","Từ chối dữ liệu");return; }
            JSONArray accepted=reply.optJSONArray("accepted_event_ids");
            HashSet<String> expected=new HashSet<>(),got=new HashSet<>();
            for(int i=0;i<batch.length();i++) expected.add(batch.getJSONObject(i).getJSONObject("frame").getString("client_event_id"));
            if (accepted!=null) for(int i=0;i<accepted.length();i++) got.add(accepted.getString(i));
            if (!expected.equals(got)) { status="GAS chưa xác nhận đúng các mẫu; giữ để gửi lại";return; }
            if (closed) return;
            synchronized(DISK_LOCK) {
                JSONArray all=load(),keep=new JSONArray();
                for(int i=0;i<all.length();i++) {
                    JSONObject item=all.getJSONObject(i);
                    if (!got.contains(item.getJSONObject("frame").getString("client_event_id"))) keep.put(item);
                }
                store(keep);
            }
            status="Đã gửi GAS "+batch.length()+" mẫu • "+MobileEvent.iso(System.currentTimeMillis());
        } catch(Exception e) { status="Chưa gửi được GAS; giữ mẫu để thử lại ("+e.getClass().getSimpleName()+")"; }
    }
    private String request(String raw,String payload) throws Exception {
        URI current=new URI(raw);String method="POST";
        for(int hop=0;hop<6;hop++) {
            if (closed) throw new Exception("Closed");
            HttpURLConnection c=(HttpURLConnection)current.toURL().openConnection();connection=c;
            c.setConnectTimeout(10000);c.setReadTimeout(15000);c.setInstanceFollowRedirects(false);c.setRequestMethod(method);
            c.setRequestProperty("Accept","application/json");
            try {
                if (method.equals("POST")) {
                    c.setDoOutput(true);c.setRequestProperty("Content-Type","application/json; charset=utf-8");
                    byte[] bytes=payload.getBytes(StandardCharsets.UTF_8);c.setFixedLengthStreamingMode(bytes.length);
                    try(java.io.OutputStream out=c.getOutputStream()) { out.write(bytes); }
                }
                int code=c.getResponseCode();
                if (code==301 || code==302 || code==303 || code==307 || code==308) {
                    String location=c.getHeaderField("Location");if(location==null) throw new Exception("Missing redirect");
                    URI next=current.resolve(location);
                    if (!GasEndpoint.allowedRedirect(current,next,code)) { status="Kiểm tra GAS đã cho phép truy cập Anyone";throw new Exception("Unsafe redirect"); }
                    if (code==301 || code==302 || code==303) method="GET";
                    current=next;continue;
                }
                if (code<200 || code>=300) throw new Exception("HTTP "+code);
                try(InputStream in=c.getInputStream()) {
                    String body=read(in,1024*1024);
                    if (!body.trim().startsWith("{")) throw new Exception("Expected JSON: check deployment doPost");
                    return body;
                }
            } finally { c.disconnect();connection=null; }
        }
        throw new Exception("Too many redirects");
    }
    private static String read(InputStream in,int max) throws Exception {
        ByteArrayOutputStream out=new ByteArrayOutputStream();byte[] bytes=new byte[8192];int n;
        while((n=in.read(bytes))!=-1) { if(out.size()+n>max) throw new Exception("Response too large");out.write(bytes,0,n); }
        return new String(out.toByteArray(),StandardCharsets.UTF_8);
    }
    public void close() { closed=true;HttpURLConnection c=connection;if(c!=null)c.disconnect();worker.shutdownNow(); }
}
