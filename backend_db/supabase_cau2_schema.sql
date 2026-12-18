-- Additive Cau 2 schema. Run in Supabase SQL Editor; leaves sensor_readings intact.
-- Node value units: lux, degrees C (already divided by 100), soil ADC raw.
-- aux units: cold-junction degrees C for temperature; millivolts for soil.
begin;

create table if not exists public.cau2_node_readings (
  id bigint generated always as identity primary key,
  node_id smallint not null check (node_id between 1 and 3),
  device_name text not null,
  sensor_type text not null,
  client_event_id text not null check (length(client_event_id) between 1 and 160),
  recorded_at timestamptz not null,
  seq bigint not null check (seq between 0 and 4294967295),
  sensor_ok boolean not null,
  value double precision,
  aux double precision,
  soil_do smallint check (soil_do in (0, 1)),
  sample_period_ms integer check (sample_period_ms between 1 and 65535),
  adv_period_ms integer check (adv_period_ms between 1 and 65535),
  created_at timestamptz not null default now(),
  unique (node_id, client_event_id),
  check ((node_id = 1 and device_name = 'I26_01' and sensor_type = 'lux')
      or (node_id = 2 and device_name = 'I26_02' and sensor_type = 'temperature')
      or (node_id = 3 and device_name = 'I26_03' and sensor_type = 'soil')),
  check (not sensor_ok or (value is not null and (
      (sensor_type = 'lux' and value >= 0 and value < 'Infinity'::float8)
      or (sensor_type = 'temperature' and value between -200 and 1350)
      or (sensor_type = 'soil' and value between 0 and 4095 and value = trunc(value))
  )))
);
create index if not exists idx_cau2_nodes_time
  on public.cau2_node_readings (node_id, recorded_at desc, id desc);

-- Also upgrades the earlier BLE-only schema, whose seq was limited to uint16.
alter table public.cau2_node_readings alter column seq type bigint;
alter table public.cau2_node_readings drop constraint if exists cau2_node_readings_seq_check;
alter table public.cau2_node_readings add constraint cau2_node_readings_seq_check check (seq between 0 and 4294967295);

-- ONE row = ONE scanner, ONE window; each RSSI is that window's median.
-- Use null RSSI and samples=0 for a missing node; never reuse its previous RSSI.
create table if not exists public.cau2_rssi_frames (
  id bigint generated always as identity primary key,
  scanner_id text not null check (scanner_id ~ '^[a-zA-Z0-9_.:-]{1,80}$'),
  client_event_id text not null check (length(client_event_id) between 1 and 160),
  recorded_at timestamptz not null, -- UTC END of the measurement window
  window_ms integer not null check (window_ms between 1000 and 10000),
  rssi_1_dbm double precision check (rssi_1_dbm >= -127 and rssi_1_dbm < 0),
  rssi_2_dbm double precision check (rssi_2_dbm >= -127 and rssi_2_dbm < 0),
  rssi_3_dbm double precision check (rssi_3_dbm >= -127 and rssi_3_dbm < 0),
  samples_1 integer not null check (samples_1 >= 0),
  samples_2 integer not null check (samples_2 >= 0),
  samples_3 integer not null check (samples_3 >= 0),
  created_at timestamptz not null default now(),
  unique (scanner_id, client_event_id),
  check ((samples_1 = 0 and rssi_1_dbm is null) or (samples_1 > 0 and rssi_1_dbm is not null)),
  check ((samples_2 = 0 and rssi_2_dbm is null) or (samples_2 > 0 and rssi_2_dbm is not null)),
  check ((samples_3 = 0 and rssi_3_dbm is null) or (samples_3 > 0 and rssi_3_dbm is not null))
);
create index if not exists idx_cau2_frames_scanner_time
  on public.cau2_rssi_frames (scanner_id, recorded_at desc, id desc);
create index if not exists idx_cau2_frames_time
  on public.cau2_rssi_frames (recorded_at desc, id desc);

-- The public dashboard reads only. Ingestion must use a trusted writer.
alter table public.cau2_node_readings enable row level security;
alter table public.cau2_rssi_frames enable row level security;
revoke all on public.cau2_node_readings, public.cau2_rssi_frames from anon, authenticated;
grant select on public.cau2_node_readings, public.cau2_rssi_frames to anon, authenticated;
grant all on public.cau2_node_readings, public.cau2_rssi_frames to service_role;
grant usage, select on sequence public.cau2_node_readings_id_seq, public.cau2_rssi_frames_id_seq to service_role;

drop policy if exists cau2_nodes_public_read on public.cau2_node_readings;
create policy cau2_nodes_public_read on public.cau2_node_readings for select to anon, authenticated using (true);
drop policy if exists cau2_frames_public_read on public.cau2_rssi_frames;
create policy cau2_frames_public_read on public.cau2_rssi_frames for select to anon, authenticated using (true);

commit;
