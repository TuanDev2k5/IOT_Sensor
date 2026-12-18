/** Cloud reader for Cau 2. Android coordinates are displayed without recomputing. */
var CAU2_ANCHORS = [
  { node_id: 1, device_name: 'I26_01', sensor_type: 'lux', x_m: 0, y_m: 0 },
  { node_id: 2, device_name: 'I26_02', sensor_type: 'temperature', x_m: 3, y_m: 0 },
  { node_id: 3, device_name: 'I26_03', sensor_type: 'soil', x_m: 0, y_m: 1 }
];
// Medians from the first 60 s of P1..P4; P0 is excluded from references.
var CAU2_FINGERPRINTS = [
  { id: 'P1', x_m: 0.5, y_m: 0.25, rssi: [-52, -65, -45] },
  { id: 'P2', x_m: 2.5, y_m: 0.25, rssi: [-60.5, -43, -67] },
  { id: 'P3', x_m: 0.5, y_m: 0.75, rssi: [-35, -61, -51] },
  { id: 'P4', x_m: 2.5, y_m: 0.75, rssi: [-66, -43, -73] }
];
var CAU2_SOIL_CALIBRATION = { dry_raw: 3102, wet_raw: 2250 };
// The reference measurements are unchanged; allow both Android estimator versions.
var CAU2_ANDROID_METHODS = ['Fingerprint WKNN k=3', 'Fingerprint WKNN k=4 + EMA'];
function cau2AndroidModelValid_(model, method) {
  if(model==='room_4x4_v1') return method==='RSSI least squares + EMA';
  return model === 'desk_3x1_p1234_v1' && CAU2_ANDROID_METHODS.indexOf(method) !== -1;
}
var CAU2_NODE_COLUMNS = 'id,node_id,device_name,sensor_type,recorded_at,seq,sensor_ok,value,aux,soil_do,sample_period_ms,adv_period_ms';
var CAU2_FRAME_COLUMNS = 'id,scanner_id,recorded_at,window_ms,rssi_1_dbm,rssi_2_dbm,rssi_3_dbm,samples_1,samples_2,samples_3,source,position_available,x_m,y_m,zone,position_method,position_reason,model_id,distance_1_m,distance_2_m,distance_3_m';

/** Run in GAS Editor after installing the new SQL tables and HTML file. */
function checkCau2Setup() {
  var result = { ok: false, html_ok: false, cloud_ok: false, nodes_with_data: 0, has_rssi_frame: false, errors: [] };
  try {
    result.html_ok = Boolean(HtmlService.createTemplateFromFile('cau2').evaluate().getContent().trim());
  } catch (err) {
    result.errors.push('Không đọc được cau2.html (chữ thường): ' + String(err.message || err));
  }
  var data = getCau2DashboardData({});
  result.cloud_ok = data.ok;
  result.nodes_with_data = data.nodes.filter(function(n) { return Boolean(n.recorded_at); }).length;
  result.has_rssi_frame = Boolean(data.frame);
  result.errors = result.errors.concat(data.errors);
  result.ok = result.html_ok && result.cloud_ok;
  Logger.log(JSON.stringify(result, null, 2));
  return result;
}

/** Callable via google.script.run or GET ?action=cau2[&scanner_id=...]. */
function getCau2DashboardData(params) {
  var nowMs = Date.now();
  var cfg = getSupabaseConfig_();
  var scannerId = String((params || {}).scanner_id || '').trim();
  var out = {
    ok: false, configured: cfg.configured, server_time_iso: new Date(nowMs).toISOString(),
    map: { width_m: 3, height_m: 1, anchors: CAU2_ANCHORS, references: CAU2_FINGERPRINTS },
    soil_calibration: CAU2_SOIL_CALIBRATION, nodes: [], frame: null,
    position: { available: false, reason: 'Chưa có dữ liệu RSSI trên Cloud.' }, errors: []
  };
  if (!cfg.configured) {
    out.errors.push('Chưa cấu hình SUPABASE_URL và SUPABASE_KEY trong Script Properties.');
    return out;
  }
  if (scannerId.length > 80 || (scannerId && !/^[a-zA-Z0-9_.:-]+$/.test(scannerId))) {
    out.errors.push('Mã bộ quét chỉ dùng chữ, số và các ký tự _ . : - (tối đa 80 ký tự).');
    return out;
  }

  // Read each node separately so one busy node cannot hide another node's last row.
  var nodeCfg = { url: cfg.url, key: cfg.key, table: 'cau2_node_readings' };
  for (var i = 0; i < CAU2_ANCHORS.length; i++) {
    var anchor = CAU2_ANCHORS[i];
    var res = supabaseGet_(nodeCfg, 'select=' + CAU2_NODE_COLUMNS + '&node_id=eq.' + anchor.node_id + '&order=recorded_at.desc,id.desc&limit=1');
    if (!res.ok) out.errors.push('Kit ' + anchor.node_id + ': ' + res.error);
    out.nodes.push(cau2Node_(anchor, res.ok && res.data.length ? res.data[0] : null, nowMs));
  }
  var frameQuery = 'select=' + CAU2_FRAME_COLUMNS + '&order=recorded_at.desc,id.desc&limit=1';
  if (scannerId) frameQuery += '&scanner_id=eq.' + encodeURIComponent(scannerId);
  var frames = supabaseGet_({ url: cfg.url, key: cfg.key, table: 'cau2_rssi_frames' }, frameQuery);
  if (!frames.ok) out.errors.push('RSSI: ' + frames.error);
  out.frame = frames.ok && frames.data.length ? frames.data[0] : null;
  // A frame belongs to one scanner and one measurement window; never mix scanners.
  if(out.frame && out.frame.model_id==='room_4x4_v1') {
    out.map={width_m:4,height_m:4,references:[],anchors:CAU2_ANCHORS.map(function(a,i){
      return Object.assign({},a,{x_m:i===1?4:0,y_m:i===2?4:0});
    })};
  }
  out.position = cau2Position_(out.frame, nowMs);
  out.ok = out.errors.length === 0;
  return out;
}

function cau2Finite_(value) {
  return typeof value === 'number' && isFinite(value);
}

function cau2AgeSec_(iso, nowMs) {
  var ts = Date.parse(String(iso || ''));
  if (!isFinite(ts) || ts > nowMs + 10000) return null;
  return Math.max(0, (nowMs - ts) / 1000);
}

function cau2Node_(anchor, row, nowMs) {
  var age = row ? cau2AgeSec_(row.recorded_at, nowMs) : null;
  var state = !row ? 'NO_DATA' : age === null ? 'UNKNOWN' : age <= 15 ? 'ONLINE' : age <= 60 ? 'DELAY' : 'OFFLINE';
  var valid = Boolean(row && row.node_id === anchor.node_id && row.sensor_type === anchor.sensor_type && row.sensor_ok === true && cau2Finite_(row.value));
  if (valid && anchor.sensor_type === 'lux') valid = row.value >= 0;
  if (valid && anchor.sensor_type === 'temperature') valid = row.value >= -200 && row.value <= 1350;
  if (valid && anchor.sensor_type === 'soil') valid = row.value >= 0 && row.value <= 4095 && Math.floor(row.value) === row.value;
  var node = {
    node_id: anchor.node_id, device_name: anchor.device_name, sensor_type: anchor.sensor_type,
    state: state, age_sec: age, recorded_at: row ? row.recorded_at : null,
    seq: row ? row.seq : null, sensor_ok: valid, value: valid ? row.value : null,
    aux: valid && cau2Finite_(row.aux) ? row.aux : null,
    soil_do: row && (row.soil_do === 0 || row.soil_do === 1) ? row.soil_do : null,
    moisture_relative_pct: null
  };
  if (valid && anchor.sensor_type === 'soil') {
    node.moisture_relative_pct = Math.round(Math.max(0, Math.min(100,
      100 * (CAU2_SOIL_CALIBRATION.dry_raw - row.value) /
      (CAU2_SOIL_CALIBRATION.dry_raw - CAU2_SOIL_CALIBRATION.wet_raw))) * 10) / 10;
  }
  return node;
}

/** Display Android coordinates; legacy RSSI-only frames retain the original k=3 estimator. */
function cau2Position_(frame, nowMs) {
  var unavailable = function(reason) { return { available: false, reason: reason }; };
  if (!frame) return unavailable('Chưa có dữ liệu RSSI trên Cloud.');
  var age = cau2AgeSec_(frame.recorded_at, nowMs);
  if (age === null) return unavailable('Thời gian RSSI không hợp lệ; kiểm tra đồng hồ bộ quét.');
  if (age > 15) return unavailable('RSSI đã quá 15 giây; đang chờ mẫu mới từ bộ quét.');
  if (!cau2Finite_(frame.window_ms) || frame.window_ms < 1000 || frame.window_ms > 10000) {
    return unavailable('Cửa sổ đo RSSI phải từ 1 đến 10 giây.');
  }
  if (frame.source === 'android' && frame.position_available !== true) {
    return unavailable(frame.position_reason || 'Android chưa xác định được vị trí.');
  }
  var vector = [], counts = [];
  for (var i = 1; i <= 3; i++) {
    var rssi = frame['rssi_' + i + '_dbm'];
    var count = frame['samples_' + i];
    if (!cau2Finite_(rssi) || rssi < -127 || rssi >= 0 || !cau2Finite_(count) || count < 3 || Math.floor(count) !== count) {
      return unavailable('Thiếu RSSI hợp lệ hoặc ít hơn 3 mẫu của Kit ' + i + ' trong cùng cửa sổ đo.');
    }
    vector.push(rssi);
    counts.push(count);
  }
  if (frame.source === 'android') {
    var room=frame.model_id==='room_4x4_v1';
    if (!cau2AndroidModelValid_(frame.model_id, frame.position_method)
        || !cau2Finite_(frame.x_m) || !cau2Finite_(frame.y_m)
        || frame.x_m < 0 || frame.x_m > (room?4:3) || frame.y_m < 0 || frame.y_m > (room?4:1)) {
      return unavailable('Tọa độ hoặc mô hình Android không hợp lệ.');
    }
    return {available:true,reason:null,x_m:frame.x_m,y_m:frame.y_m,
      zone:room?(frame.x_m<2?'Nửa trái phòng':'Nửa phải phòng'):frame.x_m<1.5?'Nửa trái bàn':'Nửa phải bàn',method:frame.position_method,source:'android',
      scanner_id:frame.scanner_id,recorded_at:frame.recorded_at,age_sec:age,rssi_dbm:vector,sample_counts:counts};
  }
  var ranked = CAU2_FINGERPRINTS.map(function(ref) {
    var sum = 0;
    for (var j = 0; j < 3; j++) sum += Math.pow(vector[j] - ref.rssi[j], 2);
    return { reference: ref, distance: Math.sqrt(sum) };
  }).sort(function(a, b) { return a.distance - b.distance; });
  var x = 0, y = 0, total = 0;
  for (var k = 0; k < 3; k++) {
    if (ranked[0].distance < 1e-9) {
      x = ranked[0].reference.x_m; y = ranked[0].reference.y_m;
      break;
    }
    var weight = 1 / ranked[k].distance;
    x += weight * ranked[k].reference.x_m;
    y += weight * ranked[k].reference.y_m;
    total += weight;
  }
  if (total > 0) { x /= total; y /= total; }
  return {
    available: true, reason: null, x_m: x, y_m: y,
    zone: x < 1.5 ? 'Nửa trái bàn' : 'Nửa phải bàn',
    method: 'Fingerprint WKNN k=3', scanner_id: frame.scanner_id,
    recorded_at: frame.recorded_at, age_sec: age, rssi_dbm: vector, sample_counts: counts,
    nearest_reference: ranked[0].reference.id,
    // Signal-space distance in dB, not a positional error in metres.
    nearest_rssi_distance_db: ranked[0].distance
  };
}
