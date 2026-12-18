/** Android HTTPS ingestion. SUPABASE_WRITE_KEY and MOBILE_UPLOAD_TOKEN stay server-side. */
function doPost(e) {
  try {
    if (!e || !e.postData || typeof e.postData.contents !== 'string' || e.postData.contents.length > 131072) {
      return jsonOutput_({ ok:false, error:'Gói gửi trống hoặc quá lớn.' });
    }
    var body;
    try { body = JSON.parse(e.postData.contents); }
    catch (ignored) { return jsonOutput_({ ok:false, error:'Gói gửi phải là JSON hợp lệ.' }); }
    var props = PropertiesService.getScriptProperties();
    var expected = String(props.getProperty('MOBILE_UPLOAD_TOKEN') || '').trim();
    if (expected.length < 24 || !body || body.upload_token !== expected) {
      return jsonOutput_({ ok:false, error:'Mã gửi MOBILE_UPLOAD_TOKEN không đúng hoặc chưa cấu hình.' });
    }
    if (body.api_version !== 1 || !Array.isArray(body.events) || body.events.length < 1 || body.events.length > 20) {
      return jsonOutput_({ ok:false, error:'Cần api_version=1 và từ 1 đến 20 mẫu trong events.' });
    }
    var now = Date.now();
    var events = body.events.map(function(event) { return mobileValidateEvent_(event,now); });
    var result = mobileWriteBatch_(events);
    return jsonOutput_(result);
  } catch (err) {
    return jsonOutput_({ ok:false, error:'Không nhận mẫu: ' + String(err.message || err).slice(0,180) });
  }
}

function mobileNumber_(n,min,max,integer) {
  return typeof n === 'number' && isFinite(n) && n >= min && n <= max && (!integer || Math.floor(n) === n);
}
function mobileIso_(raw,now) {
  if (typeof raw !== 'string' || !/(Z|[+-]\d\d:\d\d)$/.test(raw)) throw new Error('Timestamp phải có múi giờ UTC.');
  var time = Date.parse(raw);
  if (!isFinite(time) || time > now + 10000) throw new Error('Timestamp không hợp lệ hoặc đồng hồ điện thoại chạy trước.');
  return new Date(time).toISOString();
}
function mobileValidateEvent_(event,now) {
  if (!event || !event.frame || !Array.isArray(event.nodes) || event.nodes.length > 3) throw new Error('Thiếu frame/nodes.');
  var f = event.frame;
  if (typeof f.scanner_id !== 'string' || !/^[A-Za-z0-9_.:-]{1,80}$/.test(f.scanner_id)) throw new Error('Mã điện thoại không hợp lệ.');
  if (typeof f.client_event_id !== 'string' || !/^[A-Za-z0-9_.:-]{1,120}$/.test(f.client_event_id)) throw new Error('Mã mẫu không hợp lệ.');
  if (f.source !== 'android' || !cau2AndroidModelValid_(f.model_id,f.position_method)) throw new Error('Sai nguồn hoặc phiên bản mô hình.');
  if (!mobileNumber_(f.window_ms,1000,10000,true) || typeof f.position_available !== 'boolean') throw new Error('Sai cửa sổ đo hoặc trạng thái vị trí.');
  var out = {
    scanner_id:f.scanner_id,client_event_id:f.client_event_id,recorded_at:mobileIso_(f.recorded_at,now),
    window_ms:f.window_ms,source:'android',model_id:f.model_id,position_method:f.position_method,
    position_available:f.position_available,x_m:null,y_m:null,zone:null,position_reason:null
  };
  for (var i=1;i<=3;i++) {
    var count = f['samples_'+i], rssi = f['rssi_'+i+'_dbm'], distance = f['distance_'+i+'_m'];
    if (!mobileNumber_(count,0,10000,true) || (count===0 ? rssi !== null : !mobileNumber_(rssi,-127,-0.000001,false))) throw new Error('RSSI/số mẫu Kit '+i+' không hợp lệ.');
    if (distance !== null && !mobileNumber_(distance,0,100000,false)) throw new Error('Khoảng cách RSSI không hợp lệ.');
    if (f.position_available && count<3) throw new Error('Vị trí cần đủ ba kit, mỗi kit ít nhất ba mẫu.');
    out['samples_'+i]=count;out['rssi_'+i+'_dbm']=rssi;out['distance_'+i+'_m']=distance;
  }
  var room=f.model_id==='room_4x4_v1';
  if (f.position_available) {
    if (!mobileNumber_(f.x_m,0,room?4:3,false) || !mobileNumber_(f.y_m,0,room?4:1,false)) throw new Error('Tọa độ ngoài bản đồ.');
    out.x_m=f.x_m;out.y_m=f.y_m;out.zone=room?(f.x_m<2?'Nửa trái phòng':'Nửa phải phòng'):f.x_m<1.5?'Nửa trái bàn':'Nửa phải bàn';
  } else {
    if (f.x_m !== null || f.y_m !== null) throw new Error('Mẫu không có vị trí phải để tọa độ null.');
    out.position_reason=typeof f.position_reason==='string'?f.position_reason.slice(0,160):'Thiếu tín hiệu BLE.';
  }
  var seen = {};
  var nodes = event.nodes.map(function(n) {
    if (!n || !mobileNumber_(n.node_id,1,3,true) || seen[n.node_id]) throw new Error('ID cảm biến không hợp lệ/trùng.');
    seen[n.node_id]=true;
    var type = ['lux','temperature','soil'][n.node_id-1];
    if (n.device_name !== 'I26_0'+n.node_id || n.sensor_type !== type || typeof n.sensor_ok !== 'boolean') throw new Error('Sai loại cảm biến.');
    if (!mobileNumber_(n.seq,0,4294967295,true) || !mobileNumber_(n.sample_period_ms,200,10000,true) || !mobileNumber_(n.adv_period_ms,100,10000,true)) throw new Error('Sai seq/chu kỳ cảm biến.');
    var time = mobileIso_(n.recorded_at,now);
    if (Date.parse(time)>Date.parse(out.recorded_at)+1000 || Date.parse(out.recorded_at)-Date.parse(time)>10000) throw new Error('Cảm biến không thuộc cửa sổ RSSI hiện tại.');
    if (n.sensor_ok && (type==='lux'?!mobileNumber_(n.value,0,65535,false):type==='temperature'?!mobileNumber_(n.value,-200,1350,false):!mobileNumber_(n.value,0,4095,true))) throw new Error('Giá trị cảm biến ngoài dải.');
    if (n.aux !== null && !mobileNumber_(n.aux,-327.68,65535,false)) throw new Error('Giá trị phụ không hợp lệ.');
    if (type==='soil' && n.soil_do!==0 && n.soil_do!==1) throw new Error('DO phải bằng 0/1.');
    return {node_id:n.node_id,device_name:n.device_name,sensor_type:type,
      client_event_id:out.client_event_id+':node:'+n.node_id,recorded_at:time,seq:n.seq,sensor_ok:n.sensor_ok,
      value:n.sensor_ok?n.value:null,aux:n.sensor_ok?n.aux:null,soil_do:type==='soil'?n.soil_do:null,
      sample_period_ms:n.sample_period_ms,adv_period_ms:n.adv_period_ms};
  });
  return {frame:out,nodes:nodes};
}

function mobileWriteBatch_(events) {
  var cfg=getSupabaseConfig_();
  var key=String(PropertiesService.getScriptProperties().getProperty('SUPABASE_WRITE_KEY') || '').trim();
  if (!cfg.configured || !key) return {ok:false,error:'Cần SUPABASE_URL, SUPABASE_KEY và SUPABASE_WRITE_KEY trong Script Properties.'};
  var headers={apikey:key};
  if (key.indexOf('sb_')!==0) headers.Authorization='Bearer '+key;
  try {
    var res=UrlFetchApp.fetch(cfg.url+'/rest/v1/rpc/ingest_cau2_mobile_batch',{
      method:'post',contentType:'application/json',muteHttpExceptions:true,headers:headers,payload:JSON.stringify({p_events:events})
    });
    var status=res.getResponseCode();
    if (status<200 || status>=300) return {ok:false,error:'Supabase ghi HTTP '+status+'. Kiểm tra khóa ghi và SQL supabase_mobile_ingest.sql.'};
    var result=JSON.parse(res.getContentText());
    var ids=events.map(function(e) { return e.frame.client_event_id; });
    if (!result || result.ok!==true || JSON.stringify(result.accepted_event_ids)!==JSON.stringify(ids)) return {ok:false,error:'Cloud chưa xác nhận đủ các mẫu.'};
    return result;
  } catch (err) { return {ok:false,error:'Lỗi kết nối ghi Cloud; điện thoại sẽ giữ mẫu để gửi lại.'}; }
}

function getMobileReceiverHealth() {
  var props=PropertiesService.getScriptProperties();
  var read=Boolean(getSupabaseConfig_().configured),write=Boolean(String(props.getProperty('SUPABASE_WRITE_KEY')||'').trim());
  var token=String(props.getProperty('MOBILE_UPLOAD_TOKEN')||'').trim().length>=24;
  return {ok:read && write && token,read_configured:read,write_configured:write,upload_token_configured:token,
    api_version:1,model_id:'desk_3x1_p1234_v1',supported_position_methods:CAU2_ANDROID_METHODS.concat(["RSSI least squares + EMA"]),max_batch_size:20};
}
function generateMobileUploadToken() {
  var props=PropertiesService.getScriptProperties();
  if (String(props.getProperty('MOBILE_UPLOAD_TOKEN')||'').trim().length<24) props.setProperty('MOBILE_UPLOAD_TOKEN',Utilities.getUuid().replace(/-/g,'')+Utilities.getUuid().replace(/-/g,''));
  Logger.log('MOBILE_UPLOAD_TOKEN đã có trong Script Properties. Copy giá trị đó vào app; token không được in log.');
}
function checkMobileReceiverSetup() {
  var result={configured:getMobileReceiverHealth().ok,cloud:null};
  if (result.configured) result.cloud=mobileWriteBatch_([]);
  result.ok=result.configured && result.cloud && result.cloud.ok===true;
  Logger.log(JSON.stringify(result,null,2));return result;
}
