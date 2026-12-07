-- GeoBR Collab V2 (1.17.1)
-- * Sync: GD renumbers some keys of every object in each session (155/156 =
--   color key index, 108 = linked group). Clients re-sent the whole level each
--   time and overwrote each other's edits; failed replacements left copies.
--   A change only in those keys is no edit anymore (here and in the client).
-- * Levels (owner / admin / editor / viewer), cargos (titles with a color),
--   @mentions with pings, images and emotes in chat, notes in the level,
--   playtest positions, undo of one's own edits.

create or replace function geobr_private.collab_norm(p_data text) returns text
language sql immutable set search_path = '' as $$
 select coalesce(string_agg(s.a[i] || ',' || coalesce(s.a[i + 1], ''), ',' order by i), '')
 from (select string_to_array(p_data, ',') a) s, generate_series(1, coalesce(array_length(s.a, 1), 0), 2) i
 where s.a[i] not in ('155', '156', '108')
$$;

create or replace function geobr_private.collab_live(p_room uuid, p_since bigint, p_ops jsonb, p_x real, p_y real)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare r text; u uuid = auth.uid(); n int; s bigint; e jsonb; upto bigint; ops jsonb; saver boolean; created int = 0; was boolean; prev text;
 settings boolean = geobr_private.collab_client_has_settings();
begin
 perform geobr_private.require_access();
 r = geobr_private.collab_role_or_fail(p_room);
 if p_ops is null or jsonb_typeof(p_ops) <> 'array' then p_ops = '[]'::jsonb; end if;
 n = jsonb_array_length(p_ops);
 if n > 0 then
  if r not in ('owner', 'editor') then raise exception 'Somente leitura nesta sala'; end if;
  if n > 2000 then raise exception 'Muitas alteracoes de uma vez'; end if;
  saver = geobr_private.collab_can_save(p_room);
  update public.geobr_collab_rooms set live_seq = live_seq + n, updated_at = now() where id = p_room returning live_seq - n into s;
  for e in select * from jsonb_array_elements(p_ops) loop
   s = s + 1;
   if coalesce(e->>'u', '') !~ '^[A-Za-z0-9_.-]{1,40}$' or octet_length(coalesce(e->>'d', '')) > 16384 then continue; end if;
   if left(e->>'u', 2) = '__' and not saver then continue; end if;
   if geobr_private.collab_is_yellow(e->>'d') then continue; end if;
   select o.data into prev from public.geobr_collab_objects o where o.room_id = p_room and o.uid = e->>'u';
   was = prev is not null;
   -- Only GD's per-session numbers changed: not an edit (stops the resend loop of old clients).
   if was and e->>'d' is not null and left(e->>'u', 2) <> '__'
      and geobr_private.collab_norm(prev) = geobr_private.collab_norm(e->>'d') then continue; end if;
   insert into public.geobr_collab_objects(room_id, uid, data, seq, updated_by) values (p_room, e->>'u', e->>'d', s, u)
    on conflict (room_id, uid) do update set data = excluded.data, seq = excluded.seq, updated_by = excluded.updated_by;
   if left(e->>'u', 2) <> '__' then
    insert into geobr_private.collab_history(room_id, slot, seq, uid, prev, data, user_id, at)
     values (p_room, (s % 30000)::int, s, e->>'u', prev, e->>'d', u, now())
    on conflict (room_id, slot) do update set seq = excluded.seq, uid = excluded.uid, prev = excluded.prev,
     data = excluded.data, user_id = excluded.user_id, at = excluded.at;
   end if;
   if not was and e->>'d' is not null and left(e->>'u', 2) <> '__' then created = created + 1; end if;
  end loop;
  if created > 0 then perform geobr_private.social_progress(u, 'collab_objects', p_room::text || ':' || s::text, created); end if;
 end if;
 insert into public.geobr_collab_presence(room_id, user_id, display_name, x, y, updated_at)
  values (p_room, u, geobr_private.collab_display_name(), coalesce(p_x, 0), coalesce(p_y, 0), now())
  on conflict (room_id, user_id) do update set display_name = excluded.display_name, x = excluded.x, y = excluded.y, updated_at = now();
 select coalesce(jsonb_agg(jsonb_build_object('u', o.uid, 'd', o.data, 'mine', o.updated_by = u) order by o.seq)
   filter (where settings or left(o.uid, 2) <> '__'), '[]'::jsonb), max(o.seq)
  into ops, upto
  from (select * from public.geobr_collab_objects where room_id = p_room and seq > coalesce(p_since, 0) order by seq limit 3000) o;
 return jsonb_build_object(
  'seq', coalesce(upto, greatest(coalesce(p_since, 0), (select live_seq from public.geobr_collab_rooms where id = p_room))),
  'more', upto is not null and upto < (select live_seq from public.geobr_collab_rooms where id = p_room),
  'can_save', geobr_private.collab_can_save(p_room),
  'ops', ops,
  'presence', coalesce((select jsonb_agg(jsonb_build_object('name', p.display_name, 'x', p.x, 'y', p.y))
    from public.geobr_collab_presence p where p.room_id = p_room and p.user_id <> u and p.updated_at > now() - interval '12 seconds'), '[]'::jsonb));
end $$;

-- Duplicates are compared without GD's per-session numbers.
create or replace function geobr_private.collab_dupe_uids(p_room uuid) returns text[]
language sql stable security definer set search_path = '' as $$
 select coalesce(array_agg(x.uid), '{}') from (
  select o.uid, row_number() over (partition by geobr_private.collab_norm(o.data) order by o.seq, o.uid) rn
  from public.geobr_collab_objects o where o.room_id = p_room and o.data is not null and left(o.uid, 2) <> '__') x
 where x.rn > 1
$$;

create or replace function geobr_private.collab_clean(p_room uuid, p_what text)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare uids text[]; n int;
begin
 perform geobr_private.require_access();
 perform geobr_private.collab_mod_check(p_room, null);
 perform 1 from public.geobr_collab_rooms where id = p_room for update;
 if p_what = 'yellow' then
  select array_agg(o.uid) into uids from public.geobr_collab_objects o
   where o.room_id = p_room and o.data is not null and geobr_private.collab_is_yellow(o.data);
 elsif p_what = 'dupes' then
  uids = geobr_private.collab_dupe_uids(p_room);
 else raise exception 'Limpeza invalida';
 end if;
 n = geobr_private.collab_bulk(p_room, uids, array_fill(null::text, array[coalesce(cardinality(uids), 0)]));
 if n > 1500 then update public.geobr_collab_rooms set live_gen = live_gen + 1 where id = p_room; end if;
 if n > 0 then
  perform geobr_private.collab_note(p_room, null, 'clean_' || p_what, format('%s objetos', n),
   format('%s apagou %s %s', geobr_private.collab_display_name(), n, case when p_what = 'yellow' then 'portais amarelos' else 'objetos duplicados' end));
 end if;
 return jsonb_build_object('ok', true, 'removed', n);
end $$;

create or replace function geobr_private.collab_room_info(p_room uuid)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare me public.geobr_collab_members; c public.geobr_collab_rooms; rank int;
begin
 perform geobr_private.require_access();
 perform geobr_private.collab_role_or_fail(p_room);
 select * into c from public.geobr_collab_rooms where id = p_room;
 select * into me from public.geobr_collab_members m where m.room_id = p_room and m.user_id = auth.uid() and m.removed_at is null;
 rank = case when me.role = 'owner' then 3 when me.can_save then 2 else 1 end;
 return jsonb_build_object('title', c.title, 'code', c.code, 'locked', c.locked, 'rank', rank, 'role', me.role, 'muted', me.muted,
  'members', (select count(*) from public.geobr_collab_members m where m.room_id = p_room and m.removed_at is null),
  'objects', (select count(*) from public.geobr_collab_objects where room_id = p_room and data is not null and left(uid, 2) <> '__'),
  'yellow', (select count(*) from public.geobr_collab_objects where room_id = p_room and data is not null and geobr_private.collab_is_yellow(data)),
  'dupes', case when rank < 2 then 0 else coalesce(cardinality(geobr_private.collab_dupe_uids(p_room)), 0) end,
  'history_from', (select min(at) from geobr_private.collab_history where room_id = p_room),
  'bans', case when rank < 2 then '[]'::jsonb else coalesce((select jsonb_agg(jsonb_build_object('user_id', b.user_id, 'display_name', b.display_name, 'created_at', b.created_at) order by b.created_at desc)
     from geobr_private.collab_bans b where b.room_id = p_room and b.active), '[]'::jsonb) end,
  'log', case when rank < 2 then '[]'::jsonb else coalesce((select jsonb_agg(x order by x->>'at' desc) from (
     select jsonb_build_object('action', l.action, 'detail', l.detail, 'at', l.at,
      'actor', geobr_private.collab_name_of(l.actor), 'target', case when l.target is null then '' else geobr_private.collab_name_of(l.target) end) x
     from geobr_private.collab_mod_log l where l.room_id = p_room order by l.at desc limit 20) s), '[]'::jsonb) end);
end $$;

-- ------------------------------------------------------------------ V2 data
alter table public.geobr_collab_members
 add column if not exists title text,
 add column if not exists title_color integer not null default 0,
 add column if not exists pings_seen timestamptz not null default now();
alter table public.geobr_collab_presence
 add column if not exists play jsonb,
 add column if not exists play_at timestamptz;
alter table public.geobr_collab_rooms add column if not exists notes_rev integer not null default 0;
alter table geobr_private.collab_messages
 add column if not exists mentions uuid[],
 add column if not exists image text;
alter table geobr_private.collab_messages drop constraint if exists collab_messages_kind_check;
alter table geobr_private.collab_messages add constraint collab_messages_kind_check check (kind = any (array['user', 'system', 'image', 'deleted']));
create index if not exists collab_messages_mentions on geobr_private.collab_messages using gin (mentions) where mentions is not null;

create table if not exists geobr_private.collab_notes (
 id uuid primary key default gen_random_uuid(),
 room_id uuid not null references public.geobr_collab_rooms(id) on delete cascade,
 user_id uuid not null references auth.users(id) on delete cascade,
 x real not null, y real not null,
 body text not null check (char_length(body) between 1 and 150),
 color integer not null default 0,
 created_at timestamptz not null default now(),
 removed_at timestamptz);
create index if not exists collab_notes_room on geobr_private.collab_notes(room_id) where removed_at is null;
alter table geobr_private.collab_notes enable row level security;

create table if not exists geobr_private.emote_catalog (
 id integer primary key check (id = 1),
 names text[] not null,
 updated_at timestamptz not null default now());
alter table geobr_private.emote_catalog enable row level security;

create or replace function geobr_private.collab_rank(p_room uuid, p_user uuid) returns integer
language sql stable security definer set search_path = '' as $$
 select case when m.role = 'owner' then 3 when m.can_save then 2 when m.role = 'viewer' then 0 else 1 end
 from public.geobr_collab_members m where m.room_id = p_room and m.user_id = p_user and m.removed_at is null
$$;

create or replace function geobr_private.collab_level_name(p_rank integer) returns text
language sql immutable set search_path = '' as $$
 select case p_rank when 3 then 'owner' when 2 then 'admin' when 0 then 'viewer' else 'editor' end
$$;

-- ------------------------------------------------------------------ levels & cargos
create or replace function geobr_private.collab_set_member(p_room uuid, p_user uuid, p_level text, p_title text, p_color integer)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare mine int; theirs int; t text;
begin
 perform geobr_private.require_access();
 perform geobr_private.collab_role_or_fail(p_room);
 mine = geobr_private.collab_rank(p_room, auth.uid());
 if mine < 2 then raise exception 'Somente o dono e os admins gerenciam os membros'; end if;
 theirs = geobr_private.collab_rank(p_room, p_user);
 if theirs is null then raise exception 'Membro nao encontrado'; end if;
 if p_title is not null then
  if not (mine = 3 or p_user = auth.uid() or theirs < mine) then raise exception 'Voce nao pode mudar o cargo desse membro'; end if;
  t = nullif(btrim(regexp_replace(p_title, '[[:cntrl:]]', '', 'g')), '');
  if t is not null and char_length(t) > 20 then raise exception 'O cargo pode ter no maximo 20 letras'; end if;
  update public.geobr_collab_members set title = t, title_color = greatest(0, least(coalesce(p_color, 0), 11))
   where room_id = p_room and user_id = p_user and removed_at is null;
  if t is not null then
   perform geobr_private.collab_note(p_room, p_user, 'title', t, format('%s agora tem o cargo %s', geobr_private.collab_name_of(p_user), t));
  end if;
 end if;
 if p_level is not null then
  if p_user = auth.uid() then raise exception 'Voce nao pode mudar o seu proprio nivel'; end if;
  if theirs = 3 then raise exception 'O dono da sala nao muda de nivel'; end if;
  if p_level not in ('admin', 'editor', 'viewer') then raise exception 'Nivel invalido'; end if;
  if p_level = 'admin' and mine < 3 then raise exception 'Somente o dono da sala nomeia admins'; end if;
  if theirs >= mine then raise exception 'Voce nao pode mudar o nivel desse membro'; end if;
  update public.geobr_collab_members set role = case when p_level = 'viewer' then 'viewer' else 'editor' end, can_save = p_level = 'admin'
   where room_id = p_room and user_id = p_user and removed_at is null;
  perform geobr_private.collab_note(p_room, p_user, 'level_' || p_level, p_level,
   format('%s agora e %s', geobr_private.collab_name_of(p_user),
    case p_level when 'admin' then 'Admin' when 'viewer' then 'Visitante (so ver)' else 'Editor' end));
 end if;
 return jsonb_build_object('ok', true);
end $$;

create or replace function geobr_private.collab_members2(p_room uuid)
returns jsonb language plpgsql security definer set search_path = '' as $$
begin
 perform geobr_private.require_access();
 perform geobr_private.collab_role_or_fail(p_room);
 return coalesce((select jsonb_agg(coalesce(geobr_private.player_json(m.user_id), jsonb_build_object('user_id', m.user_id, 'display_name', m.display_name))
   || jsonb_build_object('rank', case when m.role = 'owner' then 3 when m.can_save then 2 when m.role = 'viewer' then 0 else 1 end,
      'title', m.title, 'title_color', m.title_color, 'muted', m.muted, 'me', m.user_id = auth.uid(),
      'online', p.updated_at > now() - interval '15 seconds', 'playing', p.play_at > now() - interval '5 seconds')
   order by m.role <> 'owner', not m.can_save, m.role = 'viewer', m.joined_at)
  from public.geobr_collab_members m left join public.geobr_collab_presence p on p.room_id = m.room_id and p.user_id = m.user_id
  where m.room_id = p_room and m.removed_at is null), '[]'::jsonb);
end $$;

-- ------------------------------------------------------------------ chat
create or replace function geobr_private.collab_msg_json(t geobr_private.collab_messages) returns jsonb
language sql stable security definer set search_path = '' as $$
 select jsonb_build_object('id', t.id, 'user_id', t.user_id, 'body', t.body, 'kind', t.kind, 'created_at', t.created_at, 'image', t.image,
  'mentions_me', auth.uid() = any(coalesce(t.mentions, '{}')),
  'sender_name', coalesce(p.display_name, m.display_name, 'Jogador'), 'icon_id', p.icon_id, 'icon_slug', p.icon_slug,
  'color1', p.color1, 'color2', p.color2, 'glow', p.glow, 'glow_color', p.glow_color,
  'title', m.title, 'title_color', m.title_color,
  'rank', case when m.role = 'owner' then 3 when m.can_save then 2 when m.role = 'viewer' then 0 else 1 end)
 from (select 1) one
 left join public.geobr_profiles p on p.user_id = t.user_id
 left join public.geobr_collab_members m on m.room_id = t.room_id and m.user_id = t.user_id
$$;

create or replace function geobr_private.collab_chat2(p_room uuid)
returns jsonb language plpgsql security definer set search_path = '' as $$
begin
 perform geobr_private.require_access();
 perform geobr_private.collab_role_or_fail(p_room);
 update public.geobr_collab_members set pings_seen = now() where room_id = p_room and user_id = auth.uid() and removed_at is null;
 return coalesce((select jsonb_agg(geobr_private.collab_msg_json(t) order by t.created_at desc)
  from (select * from geobr_private.collab_messages where room_id = p_room order by created_at desc limit 60) t), '[]'::jsonb);
end $$;

create or replace function geobr_private.collab_send2(p_room uuid, p_body text, p_id uuid, p_image text)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare u uuid = auth.uid(); old geobr_private.collab_messages; lvl int; body text = btrim(coalesce(p_body, ''));
 img text = nullif(btrim(coalesce(p_image, '')), ''); ments uuid[];
begin
 perform geobr_private.require_access('chat');
 perform geobr_private.collab_role_or_fail(p_room);
 if exists (select 1 from public.geobr_collab_members where room_id = p_room and user_id = u and muted and removed_at is null) then
  raise exception 'Voce foi silenciado no chat desta sala';
 end if;
 if p_id is null then raise exception 'Mensagem invalida'; end if;
 perform pg_advisory_xact_lock(hashtextextended('geobr-social:' || u::text, 0));
 select * into old from geobr_private.collab_messages where id = p_id;
 if found then
  if old.user_id = u and old.room_id = p_room then return jsonb_build_object('ok', true); end if;
  raise exception 'Identidade de mensagem invalida';
 end if;
 if img is not null then
  if img !~ ('^' || p_room::text || '/' || u::text || '/[A-Za-z0-9-]{8,40}[.](png|jpg)$') then raise exception 'Imagem invalida'; end if;
  if not exists (select 1 from storage.objects where bucket_id = 'geobr-collab-images' and name = img) then raise exception 'A imagem nao chegou ao servidor'; end if;
  if (select count(*) from geobr_private.collab_messages where user_id = u and image is not null and created_at > now() - interval '1 hour') >= 20 then
   raise exception 'Limite de imagens por hora atingido';
  end if;
  if body = '' then body = '[imagem]'; end if;
 end if;
 if char_length(body) not between 1 and 200 or body ~ '[[:cntrl:]]' then raise exception 'Mensagem invalida'; end if;
 if exists (select 1 from geobr_private.collab_messages where user_id = u and kind <> 'system' and created_at > now() - interval '2 seconds') then raise exception 'Aguarde 2 segundos'; end if;
 if (select count(*) from geobr_private.collab_messages where user_id = u and kind <> 'system' and created_at > now() - interval '1 hour') >= 180 then raise exception 'Limite de mensagens atingido'; end if;
 lvl = geobr_private.collab_rank(p_room, u);
 if position('@' in body) > 0 then
  with toks as (select distinct lower(x[1]) t from regexp_matches(body, '@([[:alnum:]_.-]{2,32})', 'g') x),
   mem as (select m.user_id,
     lower(regexp_replace(coalesce(nullif(btrim(p.display_name), ''), m.display_name, ''), '\s+', '', 'g')) nm,
     lower(regexp_replace(coalesce(m.title, ''), '\s+', '', 'g')) tt, (m.role = 'owner' or m.can_save) adm
    from public.geobr_collab_members m left join public.geobr_profiles p on p.user_id = m.user_id
    where m.room_id = p_room and m.removed_at is null and m.user_id <> u)
  select array_agg(distinct mem.user_id) into ments from mem join toks on
   toks.t = mem.nm or (mem.tt <> '' and toks.t = mem.tt) or (lvl >= 2 and toks.t in ('todos', 'everyone', 'all')) or (toks.t = 'admins' and mem.adm);
 end if;
 insert into geobr_private.collab_messages(id, room_id, user_id, body, kind, mentions, image)
  values (p_id, p_room, u, body, case when img is null then 'user' else 'image' end, ments, img);
 return jsonb_build_object('ok', true, 'pinged', coalesce(cardinality(ments), 0));
end $$;

create or replace function geobr_private.collab_msg_delete(p_room uuid, p_id uuid)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare t geobr_private.collab_messages;
begin
 perform geobr_private.require_access();
 perform geobr_private.collab_role_or_fail(p_room);
 select * into t from geobr_private.collab_messages where id = p_id and room_id = p_room;
 if t.id is null then raise exception 'Mensagem nao encontrada'; end if;
 if t.user_id <> auth.uid() and coalesce(geobr_private.collab_rank(p_room, auth.uid()), 0) < 2 then raise exception 'Somente o autor e os admins apagam mensagens'; end if;
 update geobr_private.collab_messages set body = '[mensagem apagada]', image = null, mentions = null, kind = 'deleted' where id = p_id;
 return jsonb_build_object('ok', true);
end $$;

-- ------------------------------------------------------------------ notes
create or replace function geobr_private.collab_notes_json(p_room uuid) returns jsonb
language sql stable security definer set search_path = '' as $$
 select coalesce(jsonb_agg(jsonb_build_object('id', n.id, 'x', n.x, 'y', n.y, 'body', n.body, 'color', n.color, 'user_id', n.user_id,
   'name', geobr_private.collab_name_of(n.user_id), 'mine', n.user_id = auth.uid(), 'created_at', n.created_at) order by n.created_at), '[]'::jsonb)
 from geobr_private.collab_notes n where n.room_id = p_room and n.removed_at is null
$$;

create or replace function geobr_private.collab_note_add(p_room uuid, p_x real, p_y real, p_body text, p_color integer)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare u uuid = auth.uid(); b text = btrim(regexp_replace(coalesce(p_body, ''), '[[:cntrl:]]', ' ', 'g'));
begin
 perform geobr_private.require_access('chat');
 perform geobr_private.collab_role_or_fail(p_room);
 if exists (select 1 from public.geobr_collab_members where room_id = p_room and user_id = u and muted and removed_at is null) then
  raise exception 'Voce foi silenciado nesta sala';
 end if;
 if char_length(b) not between 1 and 150 then raise exception 'A anotacao precisa ter de 1 a 150 letras'; end if;
 if p_x is null or p_y is null or abs(p_x) > 1e7 or abs(p_y) > 1e7 then raise exception 'Posicao invalida'; end if;
 if (select count(*) from geobr_private.collab_notes where room_id = p_room and removed_at is null) >= 300 then raise exception 'A sala ja tem 300 anotacoes'; end if;
 if (select count(*) from geobr_private.collab_notes where room_id = p_room and user_id = u and removed_at is null) >= 40 then raise exception 'Voce ja tem 40 anotacoes nesta sala'; end if;
 insert into geobr_private.collab_notes(room_id, user_id, x, y, body, color) values (p_room, u, p_x, p_y, b, greatest(0, least(coalesce(p_color, 0), 11)));
 update public.geobr_collab_rooms set notes_rev = notes_rev + 1 where id = p_room;
 return jsonb_build_object('ok', true, 'notes', geobr_private.collab_notes_json(p_room), 'notes_rev', (select notes_rev from public.geobr_collab_rooms where id = p_room));
end $$;

create or replace function geobr_private.collab_note_remove(p_room uuid, p_id uuid)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare n geobr_private.collab_notes;
begin
 perform geobr_private.require_access();
 perform geobr_private.collab_role_or_fail(p_room);
 select * into n from geobr_private.collab_notes where id = p_id and room_id = p_room and removed_at is null;
 if n.id is null then raise exception 'Anotacao nao encontrada'; end if;
 if n.user_id <> auth.uid() and coalesce(geobr_private.collab_rank(p_room, auth.uid()), 0) < 2 then raise exception 'Somente o autor e os admins apagam anotacoes'; end if;
 update geobr_private.collab_notes set removed_at = now() where id = p_id;
 update public.geobr_collab_rooms set notes_rev = notes_rev + 1 where id = p_room;
 return jsonb_build_object('ok', true, 'notes', geobr_private.collab_notes_json(p_room), 'notes_rev', (select notes_rev from public.geobr_collab_rooms where id = p_room));
end $$;

-- ------------------------------------------------------------------ live (V2)
create or replace function geobr_private.collab_live3(p_room uuid, p_since bigint, p_ops jsonb, p_x real, p_y real, p_chat timestamptz,
 p_play jsonb, p_notes_rev integer)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare u uuid = auth.uid(); res jsonb; seen timestamptz; rev int; pings jsonb = '[]'::jsonb;
begin
 res = geobr_private.collab_live2(p_room, p_since, p_ops, p_x, p_y, p_chat);
 if coalesce((res->>'removed')::boolean, false) then return res; end if;
 if p_play is not null and (jsonb_typeof(p_play) <> 'object' or octet_length(p_play::text) > 400) then p_play = null; end if;
 update public.geobr_collab_presence set play = p_play, play_at = case when p_play is null then null else now() end
  where room_id = p_room and user_id = u;
 select m.pings_seen into seen from public.geobr_collab_members m where m.room_id = p_room and m.user_id = u and m.removed_at is null;
 select coalesce(jsonb_agg(geobr_private.collab_msg_json(t) order by t.created_at), '[]'::jsonb) into pings
  from (select * from geobr_private.collab_messages where room_id = p_room and mentions is not null and u = any(mentions) and created_at > seen
        order by created_at limit 5) t;
 if jsonb_array_length(pings) > 0 then
  update public.geobr_collab_members set pings_seen = now() where room_id = p_room and user_id = u;
 end if;
 select notes_rev into rev from public.geobr_collab_rooms where id = p_room;
 return res || jsonb_build_object(
  'rank', geobr_private.collab_rank(p_room, u),
  'pings', pings,
  'notes_rev', rev,
  'notes', case when p_notes_rev is distinct from rev then geobr_private.collab_notes_json(p_room) else null end,
  'presence', coalesce((select jsonb_agg(jsonb_build_object('name', p.display_name, 'x', p.x, 'y', p.y, 'user_id', p.user_id,
     'play', case when p.play_at > now() - interval '5 seconds' then p.play end, 'title', m.title, 'title_color', m.title_color))
    from public.geobr_collab_presence p left join public.geobr_collab_members m on m.room_id = p.room_id and m.user_id = p.user_id
    where p.room_id = p_room and p.user_id <> u and p.updated_at > now() - interval '12 seconds'), '[]'::jsonb));
end $$;

-- ------------------------------------------------------------------ undo my own edits
create or replace function geobr_private.collab_revert_mine(p_room uuid, p_minutes integer)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare u uuid = auth.uid(); uids text[]; datas text[]; n int; skipped int; since timestamptz;
begin
 perform geobr_private.require_access();
 if geobr_private.collab_role_or_fail(p_room) not in ('owner', 'editor') then raise exception 'Somente leitura nesta sala'; end if;
 if p_minutes is null or p_minutes not between 1 and 1440 then raise exception 'Periodo invalido'; end if;
 since = now() - make_interval(mins => p_minutes);
 perform 1 from public.geobr_collab_rooms where id = p_room for update;
 with firsts as (
   select distinct on (h.uid) h.uid, h.prev from geobr_private.collab_history h
   where h.room_id = p_room and h.at >= since and left(h.uid, 2) <> '__' and h.user_id = u
   order by h.uid, h.seq),
  lasts as (
   select distinct on (h.uid) h.uid, h.user_id from geobr_private.collab_history h
   where h.room_id = p_room and h.uid in (select f.uid from firsts f) order by h.uid, h.seq desc),
  pick as (select f.uid, f.prev, l.user_id is not distinct from u as ok from firsts f join lasts l on l.uid = f.uid)
 select array_agg(p.uid) filter (where p.ok and o.data is distinct from p.prev),
        array_agg(p.prev) filter (where p.ok and o.data is distinct from p.prev),
        count(*) filter (where not p.ok)
  into uids, datas, skipped
  from pick p left join public.geobr_collab_objects o on o.room_id = p_room and o.uid = p.uid;
 n = geobr_private.collab_bulk(p_room, uids, datas);
 if n > 1500 then update public.geobr_collab_rooms set live_gen = live_gen + 1 where id = p_room; end if;
 if n > 0 then
  perform geobr_private.collab_note(p_room, u, 'revert_mine', format('%s min, %s objetos', p_minutes, n),
   format('%s desfez as proprias edicoes dos ultimos %s min (%s objetos)', geobr_private.collab_display_name(), p_minutes, n));
 end if;
 return jsonb_build_object('ok', true, 'reverted', n, 'skipped', coalesce(skipped, 0));
end $$;

-- ------------------------------------------------------------------ emotes
create or replace function geobr_private.emotes_get() returns jsonb
language sql stable security definer set search_path = '' as $$
 select coalesce((select to_jsonb(names) from geobr_private.emote_catalog where id = 1), '[]'::jsonb)
$$;

create or replace function geobr_private.emotes_put(p_names text[]) returns jsonb
language plpgsql security definer set search_path = '' as $$
declare clean text[];
begin
 perform geobr_private.require_access();
 select array_agg(distinct x) into clean from unnest(coalesce(p_names, '{}')) x where x ~ '^[A-Za-z0-9_]{1,40}$';
 if coalesce(cardinality(clean), 0) not between 5 and 800 then return jsonb_build_object('ok', false); end if;
 insert into geobr_private.emote_catalog(id, names) values (1, clean)
  on conflict (id) do update set names = excluded.names, updated_at = now()
  where cardinality(excluded.names) >= cardinality(geobr_private.emote_catalog.names);
 return jsonb_build_object('ok', true);
end $$;

-- ------------------------------------------------------------------ chat images
insert into storage.buckets(id, name, public, file_size_limit)
 values ('geobr-collab-images', 'geobr-collab-images', true, 2097152) on conflict (id) do nothing;
drop policy if exists geobr_collab_images_upload on storage.objects;
create policy geobr_collab_images_upload on storage.objects for insert to authenticated with check (
 bucket_id = 'geobr-collab-images'
 and name ~ '^[0-9a-f-]{36}/[0-9a-f-]{36}/[A-Za-z0-9-]{8,40}[.](png|jpg)$'
 and split_part(name, '/', 2) = (select auth.uid())::text
 and (select geobr_private.is_collab_member(split_part(name, '/', 1)::uuid)));
grant execute on function geobr_private.is_collab_member(uuid) to authenticated;

-- ------------------------------------------------------------------ public API
create or replace function public.geobr_collab_live3(p_room uuid, p_since bigint, p_ops jsonb, p_x real, p_y real, p_chat timestamptz, p_play jsonb, p_notes_rev integer)
returns jsonb language sql set search_path = '' as $$ select geobr_private.collab_live3(p_room, p_since, p_ops, p_x, p_y, p_chat, p_play, p_notes_rev) $$;
create or replace function public.geobr_collab_set_member(p_room uuid, p_user uuid, p_level text, p_title text, p_color integer)
returns jsonb language sql set search_path = '' as $$ select geobr_private.collab_set_member(p_room, p_user, p_level, p_title, p_color) $$;
create or replace function public.geobr_collab_members2(p_room uuid)
returns jsonb language sql set search_path = '' as $$ select geobr_private.collab_members2(p_room) $$;
create or replace function public.geobr_collab_chat2(p_room uuid)
returns jsonb language sql set search_path = '' as $$ select geobr_private.collab_chat2(p_room) $$;
create or replace function public.geobr_collab_send2(p_room uuid, p_body text, p_id uuid, p_image text)
returns jsonb language sql set search_path = '' as $$ select geobr_private.collab_send2(p_room, p_body, p_id, p_image) $$;
create or replace function public.geobr_collab_msg_delete(p_room uuid, p_id uuid)
returns jsonb language sql set search_path = '' as $$ select geobr_private.collab_msg_delete(p_room, p_id) $$;
create or replace function public.geobr_collab_note_add(p_room uuid, p_x real, p_y real, p_body text, p_color integer)
returns jsonb language sql set search_path = '' as $$ select geobr_private.collab_note_add(p_room, p_x, p_y, p_body, p_color) $$;
create or replace function public.geobr_collab_note_remove(p_room uuid, p_id uuid)
returns jsonb language sql set search_path = '' as $$ select geobr_private.collab_note_remove(p_room, p_id) $$;
create or replace function public.geobr_collab_revert_mine(p_room uuid, p_minutes integer)
returns jsonb language sql set search_path = '' as $$ select geobr_private.collab_revert_mine(p_room, p_minutes) $$;
create or replace function public.geobr_emotes()
returns jsonb language sql set search_path = '' as $$ select geobr_private.emotes_get() $$;
create or replace function public.geobr_emotes_put(p_names text[])
returns jsonb language sql set search_path = '' as $$ select geobr_private.emotes_put(p_names) $$;

do $$
declare f text;
begin
 foreach f in array array[
  'geobr_private.collab_norm(text)', 'geobr_private.collab_dupe_uids(uuid)', 'geobr_private.collab_rank(uuid, uuid)',
  'geobr_private.collab_level_name(integer)', 'geobr_private.collab_set_member(uuid, uuid, text, text, integer)',
  'geobr_private.collab_members2(uuid)', 'geobr_private.collab_msg_json(geobr_private.collab_messages)',
  'geobr_private.collab_chat2(uuid)', 'geobr_private.collab_send2(uuid, text, uuid, text)', 'geobr_private.collab_msg_delete(uuid, uuid)',
  'geobr_private.collab_notes_json(uuid)', 'geobr_private.collab_note_add(uuid, real, real, text, integer)',
  'geobr_private.collab_note_remove(uuid, uuid)',
  'geobr_private.collab_live3(uuid, bigint, jsonb, real, real, timestamptz, jsonb, integer)',
  'geobr_private.collab_revert_mine(uuid, integer)', 'geobr_private.emotes_get()', 'geobr_private.emotes_put(text[])',
  'public.geobr_collab_live3(uuid, bigint, jsonb, real, real, timestamptz, jsonb, integer)',
  'public.geobr_collab_set_member(uuid, uuid, text, text, integer)', 'public.geobr_collab_members2(uuid)',
  'public.geobr_collab_chat2(uuid)', 'public.geobr_collab_send2(uuid, text, uuid, text)', 'public.geobr_collab_msg_delete(uuid, uuid)',
  'public.geobr_collab_note_add(uuid, real, real, text, integer)', 'public.geobr_collab_note_remove(uuid, uuid)',
  'public.geobr_collab_revert_mine(uuid, integer)', 'public.geobr_emotes()', 'public.geobr_emotes_put(text[])']
 loop
  execute format('revoke all on function %s from public, anon', f);
  execute format('grant execute on function %s to authenticated', f);
 end loop;
end $$;

-- ------------------------------------------------------------------ 1.17.1: color channels from any editor
create or replace function geobr_private.collab_live(p_room uuid, p_since bigint, p_ops jsonb, p_x real, p_y real)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare r text; u uuid = auth.uid(); n int; s bigint; e jsonb; upto bigint; ops jsonb; saver boolean; created int = 0; was boolean; prev text;
 settings boolean = geobr_private.collab_client_has_settings();
begin
 perform geobr_private.require_access();
 r = geobr_private.collab_role_or_fail(p_room);
 if p_ops is null or jsonb_typeof(p_ops) <> 'array' then p_ops = '[]'::jsonb; end if;
 n = jsonb_array_length(p_ops);
 if n > 0 then
  if r not in ('owner', 'editor') then raise exception 'Somente leitura nesta sala'; end if;
  if n > 2000 then raise exception 'Muitas alteracoes de uma vez'; end if;
  saver = geobr_private.collab_can_save(p_room);
  update public.geobr_collab_rooms set live_seq = live_seq + n, updated_at = now() where id = p_room returning live_seq - n into s;
  for e in select * from jsonb_array_elements(p_ops) loop
   s = s + 1;
   if coalesce(e->>'u', '') !~ '^[A-Za-z0-9_.-]{1,40}$'
      or octet_length(coalesce(e->>'d', '')) > (case when e->>'u' = '__colors' then 65536 else 16384 end) then continue; end if;
   -- Settings: host / ADMs. Color channels (1.17.1): any editor.
   if left(e->>'u', 2) = '__' and not saver and e->>'u' <> '__colors' then continue; end if;
   if geobr_private.collab_is_yellow(e->>'d') then continue; end if;
   select o.data into prev from public.geobr_collab_objects o where o.room_id = p_room and o.uid = e->>'u';
   was = prev is not null;
   -- Only GD's per-session numbers changed: not an edit (stops the resend loop of old clients).
   if was and e->>'d' is not null and left(e->>'u', 2) <> '__'
      and geobr_private.collab_norm(prev) = geobr_private.collab_norm(e->>'d') then continue; end if;
   insert into public.geobr_collab_objects(room_id, uid, data, seq, updated_by) values (p_room, e->>'u', e->>'d', s, u)
    on conflict (room_id, uid) do update set data = excluded.data, seq = excluded.seq, updated_by = excluded.updated_by;
   if left(e->>'u', 2) <> '__' then
    insert into geobr_private.collab_history(room_id, slot, seq, uid, prev, data, user_id, at)
     values (p_room, (s % 30000)::int, s, e->>'u', prev, e->>'d', u, now())
    on conflict (room_id, slot) do update set seq = excluded.seq, uid = excluded.uid, prev = excluded.prev,
     data = excluded.data, user_id = excluded.user_id, at = excluded.at;
   end if;
   if not was and e->>'d' is not null and left(e->>'u', 2) <> '__' then created = created + 1; end if;
  end loop;
  if created > 0 then perform geobr_private.social_progress(u, 'collab_objects', p_room::text || ':' || s::text, created); end if;
 end if;
 insert into public.geobr_collab_presence(room_id, user_id, display_name, x, y, updated_at)
  values (p_room, u, geobr_private.collab_display_name(), coalesce(p_x, 0), coalesce(p_y, 0), now())
  on conflict (room_id, user_id) do update set display_name = excluded.display_name, x = excluded.x, y = excluded.y, updated_at = now();
 select coalesce(jsonb_agg(jsonb_build_object('u', o.uid, 'd', o.data, 'mine', o.updated_by = u) order by o.seq)
   filter (where settings or left(o.uid, 2) <> '__'), '[]'::jsonb), max(o.seq)
  into ops, upto
  from (select * from public.geobr_collab_objects where room_id = p_room and seq > coalesce(p_since, 0) order by seq limit 3000) o;
 return jsonb_build_object(
  'seq', coalesce(upto, greatest(coalesce(p_since, 0), (select live_seq from public.geobr_collab_rooms where id = p_room))),
  'more', upto is not null and upto < (select live_seq from public.geobr_collab_rooms where id = p_room),
  'can_save', geobr_private.collab_can_save(p_room),
  'ops', ops,
  'presence', coalesce((select jsonb_agg(jsonb_build_object('name', p.display_name, 'x', p.x, 'y', p.y))
    from public.geobr_collab_presence p where p.room_id = p_room and p.user_id <> u and p.updated_at > now() - interval '12 seconds'), '[]'::jsonb));
end $$;

create or replace function geobr_private.collab_live_seed(p_room uuid, p_objects jsonb)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare r text; c public.geobr_collab_rooms; n int; saver boolean;
begin
 perform geobr_private.require_access();
 r = geobr_private.collab_role_or_fail(p_room);
 if r not in ('owner', 'editor') then raise exception 'Somente leitura nesta sala'; end if;
 if jsonb_typeof(p_objects) <> 'array' or jsonb_array_length(p_objects) > 100000 then raise exception 'Level invalido'; end if;
 select * into c from public.geobr_collab_rooms where id = p_room for update;
 if c.live_seq <> 0 or exists (select 1 from public.geobr_collab_objects where room_id = p_room) then
  return jsonb_build_object('ok', false);
 end if;
 saver = geobr_private.collab_can_save(p_room);
 n = jsonb_array_length(p_objects);
 insert into public.geobr_collab_objects(room_id, uid, data, seq, updated_by)
  select p_room, e->>'u', e->>'d', 1, auth.uid() from jsonb_array_elements(p_objects) e
  where e->>'d' is not null and not geobr_private.collab_is_yellow(e->>'d') and (saver or left(e->>'u', 2) <> '__' or e->>'u' = '__colors')
    and coalesce(e->>'u', '') ~ '^[A-Za-z0-9_.-]{1,40}$' and octet_length(e->>'d') <= (case when e->>'u' = '__colors' then 65536 else 16384 end)
  on conflict do nothing;
 update public.geobr_collab_rooms set live_seq = 1, updated_at = now() where id = p_room;
 return jsonb_build_object('ok', true, 'seq', 1, 'objects', n);
end $$;

-- ------------------------------------------------------------------ 1.17.1: old clients no longer edit live
-- Their editors left copies of objects that failed to delete and sent them back as new objects.
create or replace function geobr_private.collab_client_outdated() returns boolean
language sql stable set search_path = '' as $$
 select coalesce(current_setting('request.headers', true)::json ->> 'x-geobr-version', '') ~ '^1[.]([0-9]|1[0-6])[.]'
     or coalesce(current_setting('request.headers', true)::json ->> 'x-geobr-version', '') = '1.17.0'
$$;
revoke all on function geobr_private.collab_client_outdated() from public, anon, authenticated;

create or replace function geobr_private.collab_live(p_room uuid, p_since bigint, p_ops jsonb, p_x real, p_y real)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare r text; u uuid = auth.uid(); n int; s bigint; e jsonb; upto bigint; ops jsonb; saver boolean; created int = 0; was boolean; prev text;
 settings boolean = geobr_private.collab_client_has_settings();
begin
 perform geobr_private.require_access();
 r = geobr_private.collab_role_or_fail(p_room);
 if p_ops is null or jsonb_typeof(p_ops) <> 'array' then p_ops = '[]'::jsonb; end if;
 n = jsonb_array_length(p_ops);
 if n > 0 then
  if r not in ('owner', 'editor') then raise exception 'Somente leitura nesta sala'; end if;
  if n > 2000 then raise exception 'Muitas alteracoes de uma vez'; end if;
  if geobr_private.collab_client_outdated() then
   raise exception 'Atualize o GeoBR para 1.17.1 para editar no collab ao vivo (a versao antiga duplicava objetos da sala)';
  end if;
  saver = geobr_private.collab_can_save(p_room);
  update public.geobr_collab_rooms set live_seq = live_seq + n, updated_at = now() where id = p_room returning live_seq - n into s;
  for e in select * from jsonb_array_elements(p_ops) loop
   s = s + 1;
   if coalesce(e->>'u', '') !~ '^[A-Za-z0-9_.-]{1,40}$'
      or octet_length(coalesce(e->>'d', '')) > (case when e->>'u' = '__colors' then 65536 else 16384 end) then continue; end if;
   -- Settings: host / ADMs. Color channels (1.17.1): any editor.
   if left(e->>'u', 2) = '__' and not saver and e->>'u' <> '__colors' then continue; end if;
   if geobr_private.collab_is_yellow(e->>'d') then continue; end if;
   select o.data into prev from public.geobr_collab_objects o where o.room_id = p_room and o.uid = e->>'u';
   was = prev is not null;
   -- Only GD's per-session numbers changed: not an edit (stops the resend loop of old clients).
   if was and e->>'d' is not null and left(e->>'u', 2) <> '__'
      and geobr_private.collab_norm(prev) = geobr_private.collab_norm(e->>'d') then continue; end if;
   insert into public.geobr_collab_objects(room_id, uid, data, seq, updated_by) values (p_room, e->>'u', e->>'d', s, u)
    on conflict (room_id, uid) do update set data = excluded.data, seq = excluded.seq, updated_by = excluded.updated_by;
   if left(e->>'u', 2) <> '__' then
    insert into geobr_private.collab_history(room_id, slot, seq, uid, prev, data, user_id, at)
     values (p_room, (s % 30000)::int, s, e->>'u', prev, e->>'d', u, now())
    on conflict (room_id, slot) do update set seq = excluded.seq, uid = excluded.uid, prev = excluded.prev,
     data = excluded.data, user_id = excluded.user_id, at = excluded.at;
   end if;
   if not was and e->>'d' is not null and left(e->>'u', 2) <> '__' then created = created + 1; end if;
  end loop;
  if created > 0 then perform geobr_private.social_progress(u, 'collab_objects', p_room::text || ':' || s::text, created); end if;
 end if;
 insert into public.geobr_collab_presence(room_id, user_id, display_name, x, y, updated_at)
  values (p_room, u, geobr_private.collab_display_name(), coalesce(p_x, 0), coalesce(p_y, 0), now())
  on conflict (room_id, user_id) do update set display_name = excluded.display_name, x = excluded.x, y = excluded.y, updated_at = now();
 select coalesce(jsonb_agg(jsonb_build_object('u', o.uid, 'd', o.data, 'mine', o.updated_by = u) order by o.seq)
   filter (where settings or left(o.uid, 2) <> '__'), '[]'::jsonb), max(o.seq)
  into ops, upto
  from (select * from public.geobr_collab_objects where room_id = p_room and seq > coalesce(p_since, 0) order by seq limit 3000) o;
 return jsonb_build_object(
  'seq', coalesce(upto, greatest(coalesce(p_since, 0), (select live_seq from public.geobr_collab_rooms where id = p_room))),
  'more', upto is not null and upto < (select live_seq from public.geobr_collab_rooms where id = p_room),
  'can_save', geobr_private.collab_can_save(p_room),
  'ops', ops,
  'presence', coalesce((select jsonb_agg(jsonb_build_object('name', p.display_name, 'x', p.x, 'y', p.y))
    from public.geobr_collab_presence p where p.room_id = p_room and p.user_id <> u and p.updated_at > now() - interval '12 seconds'), '[]'::jsonb));
end $$;
