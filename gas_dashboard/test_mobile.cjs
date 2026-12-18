// Offline GAS ingest tests + real embedded PostgreSQL migration/RPC checks when available.
const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict'),path=require('node:path');
const root=path.resolve(__dirname,'..'),read=name=>fs.readFileSync(path.join(__dirname,name),'utf8');
const now=Date.parse('2026-12-13T07:00:00Z');
class Clock extends Date { static now(){return now;} }
const props={SUPABASE_URL:'https://example.supabase.co',SUPABASE_KEY:'ANON_TEST',SUPABASE_WRITE_KEY:'sb_secret_WRITE_TEST',MOBILE_UPLOAD_TOKEN:'test_upload_token_12345678901234567890'};
let rpcCalls=0,failWrite=false;
const db=new Map(),logs=[];
const ctx=vm.createContext({Date:Clock,Logger:{log:s=>logs.push(s)},
  PropertiesService:{getScriptProperties:()=>({getProperty:k=>props[k]||null,setProperty:(k,v)=>{props[k]=v;}})},
  Utilities:{getUuid:()=> '12345678-1234-1234-1234-123456789012'},
  ContentService:{MimeType:{JSON:'json'},createTextOutput:content=>({content,setMimeType(){return this;}})},
  UrlFetchApp:{fetch:(url,opt)=>{
    assert.equal(opt.method,'post');assert.equal(opt.contentType,'application/json');assert.equal(opt.headers.apikey,props.SUPABASE_WRITE_KEY);
    assert.ok(!opt.headers.Authorization,'Modern secret key is not a JWT Bearer');
    assert.ok(url.endsWith('/rpc/ingest_cau2_mobile_batch'));
    rpcCalls++;
    const events=JSON.parse(opt.payload).p_events;
    let written=0;
    if(!failWrite) for(const e of events){const key=e.frame.scanner_id+':'+e.frame.client_event_id;if(!db.has(key)){db.set(key,e);written++;}}
    return {getResponseCode:()=>failWrite?403:200,getContentText:()=>JSON.stringify({ok:true,accepted_event_ids:events.map(e=>e.frame.client_event_id),written_frames:written,written_nodes:0})};
  }}
});
vm.runInContext(read('Code.gs')+'\n'+read('Cau2.gs')+'\n'+read('MobileReceiver.gs'),ctx);
function event(overrides={}){
  return {frame:{scanner_id:'phone_01',client_event_id:'session:1',recorded_at:'2026-12-13T06:59:59.000Z',window_ms:5000,
    rssi_1_dbm:-56,rssi_2_dbm:-64,rssi_3_dbm:-62,samples_1:15,samples_2:16,samples_3:17,
    distance_1_m:1.5,distance_2_m:.4,distance_3_m:1.7,source:'android',model_id:'desk_3x1_p1234_v1',
    position_method:'Fingerprint WKNN k=3',position_available:true,x_m:2.2,y_m:.6,zone:'Nửa phải bàn',position_reason:null,...overrides},
    nodes:[{node_id:3,device_name:'I26_03',sensor_type:'soil',client_event_id:'ignored_by_receiver',recorded_at:'2026-12-13T06:59:58.000Z',seq:42,sensor_ok:true,value:2400,aux:1934,soil_do:1,sample_period_ms:1000,adv_period_ms:200}]};
}
const body=events=>({api_version:1,upload_token:props.MOBILE_UPLOAD_TOKEN,events});
const post=data=>JSON.parse(ctx.doPost({postData:{contents:JSON.stringify(data)}}).content);
assert.equal(ctx.getMobileReceiverHealth().ok,true);
assert.equal(post({...body([event()]),upload_token:'wrong'}).ok,false);assert.equal(rpcCalls,0);
assert.equal(JSON.parse(ctx.doPost({postData:{contents:'{bad'}}).content).ok,false);
assert.equal(post(body([])).ok,false);
assert.equal(post(body(Array.from({length:21},()=>event()))).ok,false);
let reply=post(body([event()]));assert.equal(reply.ok,true);assert.equal(reply.written_frames,1);
assert.equal(post(body([event()])).written_frames,0,'Retry keeps the original row');
assert.equal(db.size,1);
const stored=db.values().next().value;
assert.equal(stored.nodes[0].client_event_id,'session:1:node:3');
assert.equal(stored.frame.x_m,2.2);
const position=ctx.cau2Position_(stored.frame,now);
assert.equal(position.x_m,2.2,'GAS displays Android coordinates, not its own WKNN estimate');
assert.equal(position.y_m,.6);assert.equal(position.source,'android');
assert.equal(ctx.cau2Position_({...stored.frame,recorded_at:'2026-12-13T06:59:00Z'},now).available,false);
for(const change of [
  {x_m:NaN},{x_m:4},{y_m:-1},{samples_2:2},{rssi_3_dbm:null,samples_3:0},
  {source:'unknown'},{model_id:'unknown'},{scanner_id:'x&limit=99'},
  {recorded_at:'2026-12-13T07:01:00Z'},{recorded_at:'2026-12-13T07:00:00'},
  {position_available:false,x_m:1,y_m:1}
]){
  const before=rpcCalls;assert.equal(post(body([event(change)])).ok,false);assert.equal(rpcCalls,before);
}
let invalid=event({client_event_id:'badnode'});invalid.nodes[0].value=4096;
const before=rpcCalls;
assert.equal(post(body([event({client_event_id:'atomic_before'}),invalid])).ok,false);
assert.equal(rpcCalls,before,'Validate whole batch before writing any observation');
const missing=event({client_event_id:'missing',position_available:false,x_m:null,y_m:null,rssi_3_dbm:null,samples_3:0,distance_3_m:null,position_reason:'Thiếu Kit 3'});
missing.nodes=[];
assert.equal(post(body([missing])).ok,true);
assert.equal(ctx.cau2Position_(missing.frame,now).available,false);
// Both app generations are accepted. Never run a second position filter in GAS.
const stableMethod='Fingerprint WKNN k=4 + EMA';
const stable=event({client_event_id:'stable:1',position_method:stableMethod,x_m:1.53,y_m:.47});
assert.equal(post(body([stable])).ok,true);
const displayed=ctx.cau2Position_(stable.frame,now);
assert.equal(displayed.available,true);assert.equal(displayed.x_m,1.53);assert.equal(displayed.method,stableMethod);
assert.ok(Array.from(ctx.getMobileReceiverHealth().supported_position_methods).includes(stableMethod));
assert.equal(post(body([event({position_method:'Fingerprint WKNN k=999'})])).ok,false);
assert.equal(ctx.cau2Position_({...stable.frame,position_method:'Unknown'},now).available,false);
const old=event({client_event_id:'offline_history',recorded_at:'2026-12-12T06:59:59Z'});old.nodes[0].recorded_at='2026-12-12T06:59:58Z';
assert.equal(post(body([old])).ok,true,'Offline history is stored with original measurement time');
failWrite=true;reply=post(body([event({client_event_id:'retry'})]));assert.equal(reply.ok,false);
assert.ok(!db.has('phone_01:retry'));
failWrite=false;assert.equal(post(body([event({client_event_id:'retry'})])).ok,true);
assert.equal(ctx.checkMobileReceiverSetup().ok,true);
assert.ok(!JSON.stringify(reply).includes(props.SUPABASE_WRITE_KEY));
assert.ok(!logs.join('').includes(props.MOBILE_UPLOAD_TOKEN));
const javaFixture=path.join(root,'cau2_android','app','build','outputs','test-fixtures','mobile-event.json');
if(fs.existsSync(javaFixture)){
  const actual=JSON.parse(fs.readFileSync(javaFixture,'utf8'));
  const transformed=ctx.mobileValidateEvent_(actual,now);
  assert.equal(transformed.frame.position_available,true);
  assert.equal(transformed.frame.position_method,stableMethod);
  assert.ok(Math.abs(transformed.frame.x_m-1.330877289566218)<1e-10);
  assert.equal(transformed.nodes[1].value,-15.25);
  assert.equal(transformed.nodes[1].aux,-5);
  assert.equal(post(body([actual])).ok,true,'Accept the actual Java serializer output');
  console.log('JAVA_TO_GAS_CONTRACT_OK');
}

(async()=>{
  const pgPath=path.resolve(root,'..','.codex-tools','pgtest','node_modules','@electric-sql','pglite');
  if(!fs.existsSync(pgPath)){console.log('MOBILE_GAS_OFFLINE_OK; embedded PostgreSQL not installed');return;}
  const {PGlite}=require(pgPath);
  const pg=new PGlite();
  try{
    await pg.exec('CREATE ROLE anon; CREATE ROLE authenticated; CREATE ROLE service_role BYPASSRLS;');
    await pg.exec(fs.readFileSync(path.join(root,'backend_db','supabase_cau2_schema.sql'),'utf8'));
    const migration=fs.readFileSync(path.join(root,'backend_db','supabase_mobile_ingest.sql'),'utf8');
    const priorMigration=migration.replace("position_method in ('Fingerprint WKNN k=3','Fingerprint WKNN k=4 + EMA')","position_method = 'Fingerprint WKNN k=3'");
    await pg.exec(priorMigration);
    const good=JSON.parse(JSON.stringify(stored));
    let result=await pg.query('SELECT public.ingest_cau2_mobile_batch($1::jsonb) AS result',[JSON.stringify([good])]);
    assert.equal(result.rows[0].result.written_frames,1);assert.equal(result.rows[0].result.written_nodes,1);
    result=await pg.query('SELECT public.ingest_cau2_mobile_batch($1::jsonb) AS result',[JSON.stringify([good])]);
    assert.equal(result.rows[0].result.written_frames,0);assert.equal(result.rows[0].result.written_nodes,0);
    let got=await pg.query('SELECT x_m,y_m,source FROM public.cau2_rssi_frames');
    assert.deepEqual(got.rows,[{x_m:2.2,y_m:.6,source:'android'}]);
    const stableEvent=ctx.mobileValidateEvent_(stable,now);
    await assert.rejects(pg.query('SELECT public.ingest_cau2_mobile_batch($1::jsonb)',[JSON.stringify([stableEvent])]),'Old SQL must be upgraded before installing app 1.1');
    await pg.exec(migration);await pg.exec(migration);
    const stableWrite=await pg.query('SELECT public.ingest_cau2_mobile_batch($1::jsonb) AS result',[JSON.stringify([stableEvent])]);
    assert.equal(stableWrite.rows[0].result.written_frames,1,'New filtered coordinates pass the SQL constraint');
    const stableRow=await pg.query('SELECT position_method,x_m FROM public.cau2_rssi_frames WHERE client_event_id=$1',['stable:1']);
    assert.equal(stableRow.rows[0].position_method,stableMethod);assert.equal(stableRow.rows[0].x_m,1.53);
    const valid=JSON.parse(JSON.stringify(good));valid.frame.client_event_id='rollback_first';
    valid.nodes[0].client_event_id='rollback_first:node:3';
    const bad=JSON.parse(JSON.stringify(valid));bad.frame.client_event_id='rollback_bad';bad.nodes[0].value=5000;
    await assert.rejects(pg.query('SELECT public.ingest_cau2_mobile_batch($1::jsonb)',[JSON.stringify([valid,bad])]));
    got=await pg.query('SELECT count(*)::integer AS n FROM public.cau2_rssi_frames');assert.equal(got.rows[0].n,2);
    const room=event({model_id:'room_4x4_v1',position_method:'RSSI least squares + EMA',client_event_id:'room1',x_m:3.8,y_m:3.4});
    const packet=ctx.mobileValidateEvent_(room,now);
    assert.equal(ctx.cau2Position_(packet.frame,now).y_m,3.4);
    await pg.query('SELECT public.ingest_cau2_mobile_batch($1::jsonb)',[JSON.stringify([packet])]);
    assert.throws(()=>ctx.mobileValidateEvent_({...room,frame:{...room.frame,y_m:4.1}},now));
    await pg.exec('SET ROLE anon');
    await assert.rejects(pg.query('SELECT public.ingest_cau2_mobile_batch($1::jsonb)',['[]']));
    await pg.exec('RESET ROLE; SET ROLE service_role');
    result=await pg.query('SELECT public.ingest_cau2_mobile_batch($1::jsonb) AS result',['[]']);
    assert.equal(result.rows[0].result.ok,true);
    console.log('MOBILE_GAS_POSTGRES_OK: auth, atomic batches, retry/dedup, time preservation, Android coordinates and SQL privileges');
  }finally{await pg.close();}
})().catch(error=>{console.error(error);process.exitCode=1;});
