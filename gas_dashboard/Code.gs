/**
 * Google Apps Script Cloud Backend + Web Dashboard cho Do an IoT 2026
 * Kien truc: EFR32MG21 -> UART -> PC App C -> SQLite WAL -> Supabase PostgreSQL <- GAS Web App
 *
 * Bao mat: Khong hardcode key trong code. Luu trong Project Settings -> Script Properties:
 *   - SUPABASE_URL   : https://<project-id>.supabase.co
 *   - SUPABASE_KEY   : <anon public key hoac service_role key>
 *   - SUPABASE_TABLE : sensor_readings (tuy chon, mac dinh sensor_readings)
 */

var DEFAULT_SUPABASE_TABLE = 'sensor_readings';
var SELECT_COLUMNS = [
  'id', 'device_id', 'client_event_id', 'recorded_at', 'seq',
  'lux', 'lux_raw', 's1_ok', 's1_status',
  'temp_c', 'amb_temp_c', 's2_aux', 's2_ok', 's2_mode', 's2_err',
  'sample_period_ms', 'adv_period_ms', 'filter_mode', 'sensor_mask',
  'is_anomaly', 'anomaly_reason'
].join(',');

/**
 * Entry point cho HTTP GET (tra ve Web Dashboard hoac JSON API khi co ?action=...)
 */
function doGet(e) {
  var params = (e && e.parameter) ? e.parameter : {};
  var action = String(params.action || '').toLowerCase();

  if (action === 'mobile_health') return jsonOutput_(getMobileReceiverHealth());

  if (action === 'cau2') {
    return jsonOutput_(getCau2DashboardData({ scanner_id: params.scanner_id || '' }));
  }

  if (action === 'health') {
    return jsonOutput_(testSupabaseConnection());
  }

  if (action === 'readings' || action === 'stats' || action === 'consistency') {
    var payload = getDashboardData({
      device_id: params.device_id || 'ALL',
      from_iso: params.from || '',
      to_iso: params.to || '',
      anomaly_only: params.anomaly_only === '1' || params.anomaly_only === 'true',
      limit: params.limit || 200
    });
    if (action === 'stats') {
      return jsonOutput_({
        ok: payload.ok,
        server_time_iso: payload.server_time_iso,
        device_status: payload.device_status,
        stats: payload.stats,
        error: payload.error || null
      });
    }
    if (action === 'consistency') {
      return jsonOutput_({
        ok: payload.ok,
        server_time_iso: payload.server_time_iso,
        consistency: payload.consistency,
        error: payload.error || null
      });
    }
    return jsonOutput_(payload);
  }

  if (action === 'csv') {
    var csvRes = exportCsvData({
      device_id: params.device_id || 'ALL',
      from_iso: params.from || '',
      to_iso: params.to || '',
      anomaly_only: params.anomaly_only === '1' || params.anomaly_only === 'true',
      limit: params.limit || 500
    });
    if (!csvRes.ok) {
      return jsonOutput_(csvRes);
    }
    return ContentService
      .createTextOutput(csvRes.csv)
      .setMimeType(ContentService.MimeType.CSV);
  }

  return HtmlService
    .createTemplateFromFile(params.view === 'cau2' ? 'cau2' : 'index')
    .evaluate()
    .setTitle('IoT 2026 Cloud Dashboard — EFR32MG21')
    .addMetaTag('viewport', 'width=device-width, initial-scale=1')
    .setXFrameOptionsMode(HtmlService.XFrameOptionsMode.ALLOWALL);
}

/**
 * Ham tien ich tuy chon: dien thong tin va bam Run 1 lan trong GAS Editor
 * de luu vao Script Properties (khuyen nghi xoa gia tri that sau khi luu).
 */
function setupSupabaseConfig() {
  var props = PropertiesService.getScriptProperties();
  var url = 'https://YOUR_PROJECT_ID.supabase.co';
  var key = 'YOUR_SUPABASE_ANON_KEY';

  if (url.indexOf('YOUR_PROJECT_ID') !== -1 || key.indexOf('YOUR_SUPABASE') !== -1) {
    throw new Error('Hay thay YOUR_PROJECT_ID va YOUR_SUPABASE_ANON_KEY hoac cai truc tiep trong Project Settings -> Script Properties.');
  }

  props.setProperties({
    SUPABASE_URL: url.replace(/\/+$/, ''),
    SUPABASE_KEY: key.trim(),
    SUPABASE_TABLE: DEFAULT_SUPABASE_TABLE
  }, false);

  return testSupabaseConnection();
}

/**
 * Kiem tra ket noi tu GAS sang Supabase REST API (chay thu trong Editor hoac ?action=health).
 */
function testSupabaseConnection() {
  var cfg = getSupabaseConfig_();
  var nowIso = new Date().toISOString();
  if (!cfg.configured) {
    return {
      ok: false,
      configured: false,
      status_code: 0,
      server_time_iso: nowIso,
      error: 'Chua cau hinh SUPABASE_URL va SUPABASE_KEY trong Script Properties.'
    };
  }

  var res = supabaseGet_(cfg, 'select=id,device_id,recorded_at&order=recorded_at.desc,id.desc&limit=1');
  if (!res.ok) {
    return {
      ok: false,
      configured: true,
      status_code: res.statusCode,
      server_time_iso: nowIso,
      error: res.error
    };
  }

  var latest = res.data.length > 0 ? res.data[0] : null;
  return {
    ok: true,
    configured: true,
    status_code: res.statusCode,
    server_time_iso: nowIso,
    has_data: latest !== null,
    latest_device: latest ? latest.device_id : null,
    latest_recorded_at: latest ? latest.recorded_at : null,
    error: null
  };
}

/** Run in the editor; logs a key-free checklist including the exact index file. */
function checkDeploymentSetup() {
  var result = { ok: false, index_ok: false, supabase: null, error: null };
  try {
    var html = HtmlService.createTemplateFromFile('index').evaluate().getContent();
    result.index_ok = Boolean(html && html.trim());
    if (!result.index_ok) result.error = 'File index.html dang rong.';
  } catch (err) {
    result.error = 'Khong doc duoc index.html (chu i thuong): ' + String(err.message || err);
  }
  result.supabase = testSupabaseConnection();
  result.ok = result.index_ok && result.supabase.ok;
  Logger.log(JSON.stringify(result, null, 2));
  return result;
}

/**
 * API chinh duoc goi tu index.html (qua google.script.run) de lay du lieu live & lich su.
 */
function getDashboardData(params) {
  var p = params || {};
  var cfg = getSupabaseConfig_();
  var nowMs = Date.now();
  var nowIso = new Date(nowMs).toISOString();

  if (!cfg.configured) {
    return {
      ok: false,
      configured: false,
      server_time_iso: nowIso,
      devices: [],
      latest: null,
      device_status: buildDeviceStatus_(null, nowMs),
      stats: computeStats_([]),
      consistency: computeConsistency_([]),
      rows: [],
      error: 'Chua cau hinh SUPABASE_URL va SUPABASE_KEY trong Project Settings -> Script Properties.'
    };
  }

  var deviceId = String(p.device_id || 'ALL').trim();
  var limit = clampInt_(p.limit, 10, 1000, 200);
  var queryParts = [
    'select=' + encodeURIComponent(SELECT_COLUMNS),
    'order=' + encodeURIComponent('recorded_at.desc,id.desc'),
    'limit=' + limit
  ];

  if (deviceId && deviceId !== 'ALL') {
    queryParts.push('device_id=eq.' + encodeURIComponent(deviceId));
  }
  if (p.from_iso) {
    var fromValid = normalizeIso_(p.from_iso);
    if (fromValid) {
      queryParts.push('recorded_at=gte.' + encodeURIComponent(fromValid));
    }
  }
  if (p.to_iso) {
    var toValid = normalizeIso_(p.to_iso);
    if (toValid) {
      queryParts.push('recorded_at=lte.' + encodeURIComponent(toValid));
    }
  }
  if (p.anomaly_only === true || p.anomaly_only === '1' || p.anomaly_only === 'true') {
    queryParts.push('is_anomaly=eq.1');
  }

  var rowsRes = supabaseGet_(cfg, queryParts.join('&'));
  if (!rowsRes.ok) {
    return {
      ok: false,
      configured: true,
      server_time_iso: nowIso,
      devices: [],
      latest: null,
      device_status: buildDeviceStatus_(null, nowMs),
      stats: computeStats_([]),
      consistency: computeConsistency_([]),
      rows: [],
      error: rowsRes.error
    };
  }

  var rows = rowsRes.data || [];

  /* Lay ban ghi moi nhat toan cuc (hoac theo device_id) de tinh trang thai ONLINE/OFFLINE chinh xac */
  var latestParts = [
    'select=' + encodeURIComponent(SELECT_COLUMNS),
    'order=' + encodeURIComponent('recorded_at.desc,id.desc'),
    'limit=1'
  ];
  if (deviceId && deviceId !== 'ALL') {
    latestParts.push('device_id=eq.' + encodeURIComponent(deviceId));
  }
  var latestRes = supabaseGet_(cfg, latestParts.join('&'));
  var latestRow = (latestRes.ok && latestRes.data.length > 0)
    ? latestRes.data[0]
    : (rows.length > 0 ? rows[0] : null);

  /* Lay danh sach device_id gan day */
  var devices = collectDevices_(cfg, rows, latestRow);

  return {
    ok: true,
    configured: true,
    server_time_iso: nowIso,
    devices: devices,
    latest: latestRow,
    device_status: buildDeviceStatus_(latestRow, nowMs),
    stats: computeStats_(rows),
    consistency: computeConsistency_(rows),
    rows: rows,
    error: null
  };
}

/**
 * Xuat file CSV tu truy van hien tai cho nguoi dung tai ve.
 */
function exportCsvData(params) {
  var p = params || {};
  p.limit = clampInt_(p.limit, 10, 1000, 1000);
  var data = getDashboardData(p);
  if (!data.ok) {
    return { ok: false, error: data.error };
  }

  var headers = [
    'id', 'device_id', 'client_event_id', 'recorded_at', 'seq',
    'lux', 'lux_raw', 's1_ok', 's1_status',
    'temp_c', 'amb_temp_c', 's2_aux', 's2_ok', 's2_mode', 's2_err',
    'sample_period_ms', 'adv_period_ms', 'filter_mode', 'sensor_mask',
    'is_anomaly', 'anomaly_reason'
  ];

  var lines = [headers.join(',')];
  for (var i = 0; i < data.rows.length; i++) {
    var row = data.rows[i];
    var cols = [];
    for (var j = 0; j < headers.length; j++) {
      cols.push(csvEscape_(row[headers[j]]));
    }
    lines.push(cols.join(','));
  }

  var stamp = Utilities.formatDate(new Date(), 'Asia/Ho_Chi_Minh', 'yyyyMMdd_HHmmss');
  var dev = (p.device_id && p.device_id !== 'ALL') ? p.device_id : 'all_devices';
  return {
    ok: true,
    filename: 'iot_2026_' + dev + '_' + stamp + '.csv',
    csv: '\ufeff' + lines.join('\r\n')
  };
}

/* ==================== PRIVATE HELPERS ==================== */

function getSupabaseConfig_() {
  var props = PropertiesService.getScriptProperties();
  var url = String(props.getProperty('SUPABASE_URL') || '').trim().replace(/\/+$/, '');
  var key = String(props.getProperty('SUPABASE_KEY') || '').trim();
  var table = String(props.getProperty('SUPABASE_TABLE') || DEFAULT_SUPABASE_TABLE).trim() || DEFAULT_SUPABASE_TABLE;
  return {
    configured: Boolean(url && key),
    url: url,
    key: key,
    table: table
  };
}

function supabaseGet_(cfg, queryString) {
  var endpoint = cfg.url + '/rest/v1/' + encodeURIComponent(cfg.table) + '?' + queryString;
  try {
    var resp = UrlFetchApp.fetch(endpoint, {
      method: 'get',
      muteHttpExceptions: true,
      headers: {
        apikey: cfg.key,
        Authorization: 'Bearer ' + cfg.key,
        Accept: 'application/json'
      }
    });
    var code = resp.getResponseCode();
    var text = resp.getContentText() || '';
    if (code < 200 || code >= 300) {
      return {
        ok: false,
        statusCode: code,
        data: [],
        error: 'Supabase HTTP ' + code + ': ' + text.slice(0, 220)
      };
    }
    var parsed = text ? JSON.parse(text) : [];
    return {
      ok: true,
      statusCode: code,
      data: Array.isArray(parsed) ? parsed : [],
      error: null
    };
  } catch (err) {
    return {
      ok: false,
      statusCode: 0,
      data: [],
      error: 'Loi ket noi Supabase: ' + (err && err.message ? err.message : String(err))
    };
  }
}

function collectDevices_(cfg, rows, latestRow) {
  var seen = {};
  var list = [];
  var add = function(id) {
    if (id && !seen[id]) {
      seen[id] = true;
      list.push(id);
    }
  };

  if (latestRow && latestRow.device_id) {
    add(latestRow.device_id);
  }
  for (var i = 0; i < rows.length; i++) {
    add(rows[i].device_id);
  }

  var devRes = supabaseGet_(cfg, 'select=device_id&order=id.desc&limit=200');
  if (devRes.ok) {
    for (var j = 0; j < devRes.data.length; j++) {
      add(devRes.data[j].device_id);
    }
  }
  return list;
}

function buildDeviceStatus_(latestRow, nowMs) {
  if (!latestRow || !latestRow.recorded_at) {
    return {
      state: 'NO_DATA',
      label: 'CHƯA CÓ DỮ LIỆU',
      age_sec: null,
      last_seen_iso: null,
      device_id: null
    };
  }
  var tsMs = Date.parse(latestRow.recorded_at);
  if (isNaN(tsMs)) {
    return {
      state: 'UNKNOWN',
      label: 'KHÔNG RÕ',
      age_sec: null,
      last_seen_iso: latestRow.recorded_at,
      device_id: latestRow.device_id
    };
  }

  var ageSec = Math.max(0, Math.round((nowMs - tsMs) / 1000));
  var state = 'OFFLINE';
  var label = 'OFFLINE';
  if (ageSec <= 15) {
    state = 'ONLINE';
    label = 'ONLINE';
  } else if (ageSec <= 60) {
    state = 'DELAY';
    label = 'DELAY';
  }

  return {
    state: state,
    label: label,
    age_sec: ageSec,
    last_seen_iso: latestRow.recorded_at,
    device_id: latestRow.device_id
  };
}

function computeStats_(rows) {
  var total = rows.length;
  var anomalyCount = 0;
  var luxVals = [];
  var tempVals = [];
  var ambVals = [];

  for (var i = 0; i < total; i++) {
    var r = rows[i];
    if (Number(r.is_anomaly) === 1) {
      anomalyCount++;
    }
    if (Number(r.s1_ok) === 1 && isFinite(Number(r.lux))) {
      luxVals.push(Number(r.lux));
    }
    if (Number(r.s2_ok) === 1 && isFinite(Number(r.temp_c))) {
      tempVals.push(Number(r.temp_c));
    }
    if (Number(r.s2_mode) === 2 && Number(r.s2_err) !== 4 && Number(r.s2_err) !== 5 && isFinite(Number(r.amb_temp_c))) {
      ambVals.push(Number(r.amb_temp_c));
    }
  }

  return {
    count: total,
    anomaly_count: anomalyCount,
    lux: summarizeSeries_(luxVals, 1),
    temp_c: summarizeSeries_(tempVals, 2),
    amb_temp_c: summarizeSeries_(ambVals, 2)
  };
}

function computeConsistency_(rows) {
  if (!rows.length) {
    return {
      checked_rows: 0,
      duplicate_event_ids: 0,
      invalid_range_rows: 0,
      seq_gaps: 0,
      s1_ok_rate: 0,
      s2_ok_rate: 0
    };
  }

  var seenKeys = {};
  var duplicates = 0;
  var invalidRange = 0;
  var s1Ok = 0;
  var s2Ok = 0;

  /* Sao chep va sap xep tang dan theo thoi gian de kiem tra gap seq */
  var chrono = rows.slice().sort(function(a, b) {
    var ta = Date.parse(a.recorded_at) || 0;
    var tb = Date.parse(b.recorded_at) || 0;
    if (ta !== tb) return ta - tb;
    return Number(a.id || 0) - Number(b.id || 0);
  });

  var lastSeqByDev = {};
  var seqGaps = 0;

  for (var i = 0; i < chrono.length; i++) {
    var r = chrono[i];
    var key = String(r.device_id || '') + '::' + String(r.client_event_id || '');
    if (seenKeys[key]) {
      duplicates++;
    } else {
      seenKeys[key] = true;
    }

    var lux = Number(r.lux);
    var temp = Number(r.temp_c);
    if (!isFinite(lux) || lux < 0 || lux > 65535 || !isFinite(temp) || temp < -200 || temp > 1350) {
      invalidRange++;
    }

    if (Number(r.s1_ok) === 1) s1Ok++;
    if (Number(r.s2_ok) === 1) s2Ok++;

    var dev = String(r.device_id || 'default');
    var curSeq = Number(r.seq);
    if (isFinite(curSeq)) {
      if (Object.prototype.hasOwnProperty.call(lastSeqByDev, dev)) {
        var prevSeq = lastSeqByDev[dev];
        if (curSeq > prevSeq && (curSeq - prevSeq) > 1) {
          seqGaps += (curSeq - prevSeq - 1);
        }
      }
      lastSeqByDev[dev] = curSeq;
    }
  }

  return {
    checked_rows: rows.length,
    duplicate_event_ids: duplicates,
    invalid_range_rows: invalidRange,
    seq_gaps: seqGaps,
    s1_ok_rate: Math.round((s1Ok * 1000) / rows.length) / 10,
    s2_ok_rate: Math.round((s2Ok * 1000) / rows.length) / 10
  };
}

function summarizeSeries_(vals, decimals) {
  if (!vals.length) {
    return { count: 0, min: null, max: null, mean: null, median: null };
  }
  var sorted = vals.slice().sort(function(a, b) { return a - b; });
  var sum = 0;
  for (var i = 0; i < sorted.length; i++) {
    sum += sorted[i];
  }
  var mid = Math.floor(sorted.length / 2);
  var med = (sorted.length % 2 === 1)
    ? sorted[mid]
    : (sorted[mid - 1] + sorted[mid]) / 2;

  return {
    count: sorted.length,
    min: roundTo_(sorted[0], decimals),
    max: roundTo_(sorted[sorted.length - 1], decimals),
    mean: roundTo_(sum / sorted.length, decimals),
    median: roundTo_(med, decimals)
  };
}

function roundTo_(num, decimals) {
  var factor = Math.pow(10, decimals);
  return Math.round(num * factor) / factor;
}

function clampInt_(val, minVal, maxVal, defVal) {
  var n = parseInt(val, 10);
  if (isNaN(n)) return defVal;
  if (n < minVal) return minVal;
  if (n > maxVal) return maxVal;
  return n;
}

function normalizeIso_(raw) {
  var ms = Date.parse(String(raw || ''));
  return isNaN(ms) ? '' : new Date(ms).toISOString();
}

function csvEscape_(v) {
  var s = (v === null || v === undefined) ? '' : String(v);
  if (s.indexOf('"') !== -1 || s.indexOf(',') !== -1 || s.indexOf('\n') !== -1 || s.indexOf('\r') !== -1) {
    return '"' + s.replace(/"/g, '""') + '"';
  }
  return s;
}

function jsonOutput_(obj) {
  return ContentService
    .createTextOutput(JSON.stringify(obj))
    .setMimeType(ContentService.MimeType.JSON);
}
