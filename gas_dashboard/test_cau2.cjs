// Offline contract, estimator and UI-state checks. No Cloud reads/writes.
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const path = require('node:path');
const read = name => fs.readFileSync(path.join(__dirname, name), 'utf8');
const now = Date.parse('2026-12-13T07:00:00Z');
let clock = now;
class ClockDate extends Date { static now() { return clock; } }
let properties = {SUPABASE_URL:'https://example.supabase.co', SUPABASE_KEY:'TEST_KEY_NOT_REAL'};
const requests = [], logs = [];
let rows = [], frames = [], failingNode = null;
let lastTemplate;
const ctx = vm.createContext({
  Date:ClockDate,
  Logger:{log:value => logs.push(value)},
  PropertiesService:{getScriptProperties:() => ({getProperty:key => properties[key] || null})},
  HtmlService:{XFrameOptionsMode:{ALLOWALL:'ALLOWALL'}, createTemplateFromFile:name => {
    lastTemplate = name;
    const result = {getContent:() => read(name + '.html'), setTitle:() => result, addMetaTag:() => result, setXFrameOptionsMode:() => result};
    return {evaluate:() => result};
  }},
  ContentService:{MimeType:{JSON:'JSON'}, createTextOutput:content => ({content,setMimeType() { return this; }})},
  UrlFetchApp:{fetch:(endpoint, options) => {
    assert.equal(options.method, 'get', 'Cloud access is read only');
    assert.equal(options.headers.apikey, properties.SUPABASE_KEY);
    const url = new URL(endpoint); requests.push(url);
    let selected, status = 200;
    if (url.pathname.endsWith('/cau2_node_readings')) {
      const id = Number(url.searchParams.get('node_id').slice(3));
      selected = rows.filter(row => row.node_id === id);
      if (id === failingNode) status = 403;
    } else if (url.pathname.endsWith('/cau2_rssi_frames')) {
      const filter = url.searchParams.get('scanner_id');
      selected = frames.filter(row => !filter || row.scanner_id === filter.slice(3));
    } else { throw new Error('Unexpected table: ' + url.pathname); }
    selected.sort((a,b) => Date.parse(b.recorded_at) - Date.parse(a.recorded_at) || b.id - a.id);
    return {getResponseCode:() => status, getContentText:() => status === 200 ? JSON.stringify(selected.slice(0,1)) : 'denied'};
  }}
});
vm.runInContext(read('Code.gs') + '\n' + read('Cau2.gs'), ctx);
function frame(overrides = {}) {
  return {id:1, scanner_id:'phone_01', recorded_at:new Date(now-1000).toISOString(), window_ms:5000,
    rssi_1_dbm:-56,rssi_2_dbm:-64,rssi_3_dbm:-62,samples_1:12,samples_2:15,samples_3:13,...overrides};
}
function node(id, value, overrides = {}) {
  return {id, node_id:id, device_name:'I26_0' + id, sensor_type:['lux','temperature','soil'][id-1],
    recorded_at:new Date(now-1000).toISOString(),seq:42,sensor_ok:true,value,aux:id===2?26.75:id===3?1934:0,soil_do:id===3?1:null,...overrides};
}
const plain = value => JSON.parse(JSON.stringify(value));

// Regression against the held-out P0 calculation; not an accuracy guarantee.
const center = ctx.cau2Position_(frame(), now);
assert.equal(center.available, true);
assert.ok(Math.abs(center.x_m - 1.1282620489652422) < 1e-10);
assert.ok(Math.abs(center.y_m - 0.3949414454492842) < 1e-10);
assert.equal(center.zone, 'Nửa trái bàn');
for (const ref of ctx.CAU2_FINGERPRINTS) {
  const p = ctx.cau2Position_(frame({rssi_1_dbm:ref.rssi[0],rssi_2_dbm:ref.rssi[1],rssi_3_dbm:ref.rssi[2]}), now);
  assert.equal(p.x_m, ref.x_m); assert.equal(p.y_m, ref.y_m);
}
for (const f of [null, frame({recorded_at:new Date(now-15001).toISOString()}),frame({recorded_at:'bad'}),
  frame({recorded_at:new Date(now+11000).toISOString()}),frame({rssi_3_dbm:null,samples_3:0}),
  frame({samples_2:2}),frame({samples_1:3.5}),frame({rssi_1_dbm:0}),frame({rssi_1_dbm:'-56'}),
  frame({window_ms:11000}),frame({window_ms:0})]) {
  assert.equal(ctx.cau2Position_(f, now).available, false, 'Invalid, incomplete or stale RSSI must hide position');
}
const soilAnchor = ctx.CAU2_ANCHORS[2];
for (const [raw, pct] of [[3102,0],[2676,50],[2250,100],[2100,100],[2400,82.4]]) {
  assert.equal(ctx.cau2Node_(soilAnchor,node(3,raw),now).moisture_relative_pct, pct);
}
for (const row of [node(3,null),node(3,-1),node(3,4096),node(3,2300.5),node(3,2300,{sensor_ok:false}),node(3,2300,{sensor_type:'temperature'})]) {
  const n = ctx.cau2Node_(soilAnchor,row,now);
  assert.equal(n.value,null); assert.equal(n.moisture_relative_pct,null);
}
assert.equal(ctx.cau2Node_(soilAnchor,null,now).state, 'NO_DATA');
assert.equal(ctx.cau2Node_(soilAnchor,node(3,2400,{recorded_at:new Date(now-16000).toISOString()}),now).state, 'DELAY');
assert.equal(ctx.cau2Node_(soilAnchor,node(3,2400,{recorded_at:new Date(now-61000).toISOString()}),now).state, 'OFFLINE');

// Empty table is a successful connection, but is never fabricated as live data.
let data = ctx.getCau2DashboardData({});
assert.equal(data.ok,true); assert.equal(data.nodes.length,3); assert.equal(data.position.available,false);
assert.ok(data.nodes.every(n => n.state==='NO_DATA' && n.value===null));
rows = [node(1,25),node(2,30.25),node(3,2400)]; frames = [frame()];
data = ctx.getCau2DashboardData({scanner_id:'phone_01'});
assert.equal(data.ok,true); assert.equal(data.position.available,true);
assert.deepEqual(plain(data.nodes.map(n=>n.value)),[25,30.25,2400]);
assert.equal(ctx.checkCau2Setup().ok,true);
assert.equal(ctx.checkCau2Setup().nodes_with_data,3);
assert.ok(!JSON.stringify(data).includes(properties.SUPABASE_KEY));
assert.ok(!logs.join('').includes(properties.SUPABASE_KEY));

// One entire RSSI frame is selected, even when a different scanner is newer.
frames.push(frame({id:2,scanner_id:'other_phone',recorded_at:new Date(now).toISOString(),rssi_3_dbm:null,samples_3:0}));
assert.equal(ctx.getCau2DashboardData({scanner_id:'phone_01'}).position.available,true);
assert.equal(ctx.getCau2DashboardData({}).position.available,false);
assert.equal(ctx.getCau2DashboardData({scanner_id:'missing_phone'}).frame,null);
const previousCount = requests.length;
assert.equal(ctx.getCau2DashboardData({scanner_id:'x&limit=999'}).ok,false);
assert.equal(requests.length,previousCount,'Invalid filters do not reach Supabase');
failingNode = 2;
data = ctx.getCau2DashboardData({});
assert.equal(data.ok,false); assert.equal(data.nodes[1].state,'NO_DATA'); assert.equal(data.nodes[2].value,2400);
failingNode = null;
properties = {};
assert.equal(ctx.getCau2DashboardData({}).ok,false);
properties = {SUPABASE_URL:'https://example.supabase.co',SUPABASE_KEY:'TEST_KEY_NOT_REAL'};
ctx.doGet({parameter:{view:'cau2'}}); assert.equal(lastTemplate,'cau2');
ctx.doGet({parameter:{}}); assert.equal(lastTemplate,'index');
assert.equal(JSON.parse(ctx.doGet({parameter:{action:'cau2'}}).content).nodes.length,3);

// Small DOM harness verifies loading/error/staleness transitions of the actual UI script.
const html = read('cau2.html');
const elements = {};
for (const match of html.matchAll(/\bid="([^"]+)"/g)) {
  assert.ok(!elements[match[1]],'Unique HTML IDs');
  elements[match[1]] = {textContent:'',value:'',checked:true,disabled:false,style:{},attrs:{},handlers:{},
    addEventListener(event,handler) {this.handlers[event]=handler;},
    setAttribute(key,value) {this.attrs[key]=value;},removeAttribute(key) {delete this.attrs[key];}};
}
elements.positionMarker.attrs.hidden = '';
elements.refreshPeriod.value = '5000';
const intervals = [];
let success, failure, pending = [];
const runner = {withSuccessHandler(fn) {success=fn;return this;},withFailureHandler(fn) {failure=fn;return this;},
  getCau2DashboardData(params) {pending.push({params,onSuccess:success,onFailure:failure});}};
const ui = vm.createContext({Date:ClockDate,document:{getElementById:id=>{assert.ok(elements[id],id);return elements[id];}},
  google:{script:{run:runner}},setInterval:(fn,ms)=>{intervals.push({fn,ms});return intervals.length;},clearInterval:()=>{}});
for (const script of html.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)) {
  if (script[1].trim()) vm.runInContext(script[1],ui);
}
assert.equal(pending.length,1,'Initial Cloud read');
frames = [frame()];
const fresh = plain(ctx.getCau2DashboardData({}));
pending.shift().onSuccess(fresh);
assert.ok(!('hidden' in elements.positionMarker.attrs),'Fresh frame shows position');
assert.ok(elements.coordinates.textContent.includes('1,13'));
assert.equal(elements.samples3.textContent,'13');
assert.ok(elements.nearestKit.textContent.includes('Kit 1'));
assert.ok(elements.nearestArrow.attrs.x2<elements.nearestArrow.attrs.x1);
assert.ok(elements.nearestArrow.attrs.y2>elements.nearestArrow.attrs.y1);
frames=[frame({source:'android',position_available:true,position_method:'RSSI least squares + EMA',model_id:'room_4x4_v1',x_m:.5,y_m:3.8})];
elements.refresh.handlers.click();
pending.shift().onSuccess(plain(ctx.getCau2DashboardData({})));
assert.equal(elements.floorMap.attrs.viewBox,'0 0 620 630');
assert.ok(elements.nearestKit.textContent.includes('Kit 3'));
assert.ok(elements.nearestArrow.attrs.y2<elements.nearestArrow.attrs.y1);
assert.ok(elements.baselines.textContent.includes('5,66'));
frames=[frame()];
clock += 16000;
intervals.find(item=>item.ms===1000).fn();
assert.ok('hidden' in elements.positionMarker.attrs,'Position ages out while page is left open');
assert.ok(elements.state1.textContent.includes('DELAY'));
assert.ok('hidden' in elements.nearestArrow.attrs);
assert.equal(elements.nearestKit.textContent,'');
clock = now;
elements.refresh.handlers.click();
pending.shift().onFailure(new Error('Offline'));
assert.equal(elements.errors.textContent,'Offline');
assert.ok('hidden' in elements.positionMarker.attrs);
elements.refresh.handlers.click();
pending.shift().onSuccess(plain(ctx.getCau2DashboardData({})));
assert.ok(!('hidden' in elements.positionMarker.attrs),'Reconnect resumes fresh position');
elements.refresh.handlers.click();
clock += 20000;
pending.shift().onSuccess(fresh);
assert.ok('hidden' in elements.positionMarker.attrs,'Slow RPC cannot rejuvenate old data');
clock = now;
elements.refresh.handlers.click();
pending.shift().onSuccess({ok:false,nodes:[],position:{available:false,reason:'Not configured'},errors:['Not configured']});
assert.equal(elements.value3.textContent,'— %','Empty/error response clears old sensor values');
assert.ok(elements.state3.textContent.includes('CHƯA CÓ'));
console.log('CAU2_OFFLINE_OK: Cloud read contract, WKNN, calibration, missing/stale data, routing and UI recovery; deployment not tested');
