-- Run AFTER supabase_cau2_schema.sql. Adds mobile coordinates and an atomic writer RPC.
-- Existing sensor data and legacy RSSI rows are preserved.
begin;
alter table public.cau2_rssi_frames
  add column if not exists source text not null default 'legacy_rssi',
  add column if not exists position_available boolean not null default false,
  add column if not exists x_m double precision,
  add column if not exists y_m double precision,
  add column if not exists zone text,
  add column if not exists position_method text,
  add column if not exists position_reason text,
  add column if not exists model_id text,
  add column if not exists distance_1_m double precision,
  add column if not exists distance_2_m double precision,
  add column if not exists distance_3_m double precision;

alter table public.cau2_rssi_frames drop constraint if exists cau2_mobile_position_valid;
alter table public.cau2_rssi_frames add constraint cau2_mobile_position_valid check (
  source in ('legacy_rssi','android') and (source <> 'android' or (
    model_id is not null and position_method is not null and ((model_id = 'desk_3x1_p1234_v1'
    and position_method in ('Fingerprint WKNN k=3','Fingerprint WKNN k=4 + EMA'))
      or (model_id='room_4x4_v1' and position_method='RSSI least squares + EMA'))
    and ((position_available and x_m is not null and y_m is not null
          and x_m between 0 and (case when model_id='room_4x4_v1' then 4 else 3 end)
          and y_m between 0 and (case when model_id='room_4x4_v1' then 4 else 1 end)
          and samples_1 >= 3 and samples_2 >= 3 and samples_3 >= 3
          and zone is not null and zone = case when model_id='room_4x4_v1' then
            case when x_m<2 then 'Nửa trái phòng' else 'Nửa phải phòng' end
            when x_m < 1.5 then 'Nửa trái bàn' else 'Nửa phải bàn' end)
      or (not position_available and x_m is null and y_m is null))
  ))
);

create or replace function public.ingest_cau2_mobile_batch(p_events jsonb)
returns jsonb language plpgsql security invoker set search_path = public as $$
declare
  e jsonb; f jsonb; n jsonb; ids jsonb := '[]'::jsonb;
  written_frames integer := 0; written_nodes integer := 0; changed integer;
begin
  if jsonb_typeof(p_events) <> 'array' or jsonb_array_length(p_events) > 20 then
    raise exception 'events_must_be_array_max_20';
  end if;
  -- Empty array is a permission/schema probe used by the GAS Editor diagnostic.
  for e in select value from jsonb_array_elements(p_events) loop
    f := e->'frame';
    if f->>'source' <> 'android' then raise exception 'android_source_required'; end if;
    insert into public.cau2_rssi_frames (
      scanner_id,client_event_id,recorded_at,window_ms,
      rssi_1_dbm,rssi_2_dbm,rssi_3_dbm,samples_1,samples_2,samples_3,
      source,position_available,x_m,y_m,zone,position_method,position_reason,model_id,
      distance_1_m,distance_2_m,distance_3_m
    ) values (
      f->>'scanner_id',f->>'client_event_id',(f->>'recorded_at')::timestamptz,(f->>'window_ms')::integer,
      (f->>'rssi_1_dbm')::float8,(f->>'rssi_2_dbm')::float8,(f->>'rssi_3_dbm')::float8,
      (f->>'samples_1')::integer,(f->>'samples_2')::integer,(f->>'samples_3')::integer,
      'android',(f->>'position_available')::boolean,(f->>'x_m')::float8,(f->>'y_m')::float8,
      f->>'zone',f->>'position_method',f->>'position_reason',f->>'model_id',
      (f->>'distance_1_m')::float8,(f->>'distance_2_m')::float8,(f->>'distance_3_m')::float8
    ) on conflict (scanner_id,client_event_id) do nothing;
    get diagnostics changed = row_count;
    written_frames := written_frames + changed;
    for n in select value from jsonb_array_elements(coalesce(e->'nodes','[]'::jsonb)) loop
      insert into public.cau2_node_readings (
        node_id,device_name,sensor_type,client_event_id,recorded_at,seq,sensor_ok,
        value,aux,soil_do,sample_period_ms,adv_period_ms
      ) values (
        (n->>'node_id')::smallint,n->>'device_name',n->>'sensor_type',n->>'client_event_id',
        (n->>'recorded_at')::timestamptz,(n->>'seq')::bigint,(n->>'sensor_ok')::boolean,
        (n->>'value')::float8,(n->>'aux')::float8,(n->>'soil_do')::smallint,
        (n->>'sample_period_ms')::integer,(n->>'adv_period_ms')::integer
      ) on conflict (node_id,client_event_id) do nothing;
      get diagnostics changed = row_count;
      written_nodes := written_nodes + changed;
    end loop;
    ids := ids || jsonb_build_array(f->>'client_event_id');
  end loop;
  return jsonb_build_object('ok',true,'accepted_event_ids',ids,'written_frames',written_frames,'written_nodes',written_nodes);
end;
$$;
revoke all on function public.ingest_cau2_mobile_batch(jsonb) from public,anon,authenticated;
grant execute on function public.ingest_cau2_mobile_batch(jsonb) to service_role;
commit;
