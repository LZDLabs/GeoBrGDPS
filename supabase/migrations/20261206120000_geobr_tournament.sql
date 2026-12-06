-- GeoBR Tournament (Copa GeoBR): requests -> staff approval -> tournament
-- account (name + password) -> automatic place in the bracket of an open
-- tournament of the chosen game; staff sets levels (GDPS IDs) and results;
-- match rating (per tournament, starts at 0) and tournament rating (global);
-- trophies; live progress with chat. Identity of a request is the GDPS
-- account (accountID + gjp2, checked against geobr_gdps.accounts).
create schema if not exists geobr_tour;
revoke all on schema geobr_tour from public, anon, authenticated;

create table if not exists geobr_tour.players (
  id bigserial primary key,
  gdps_account bigint unique not null,
  gdps_name text not null,
  name text unique not null check (name ~ '^[A-Za-z0-9_ ]{3,20}$'),
  pass_hash text not null,
  role text not null default 'player' check (role in ('player', 'staff', 'owner')),
  rating integer not null default 1000,
  trophies integer not null default 0,
  created_at timestamptz not null default now());
create table if not exists geobr_tour.sessions (
  token_hash text primary key,
  player_id bigint not null references geobr_tour.players(id),
  expires_at timestamptz not null);
create table if not exists geobr_tour.tournaments (
  id bigserial primary key,
  name text not null check (char_length(name) between 3 and 40),
  category text not null check (category in ('geral', 'gamemode', 'creator')),
  gamemode text,
  size integer not null check (size in (4, 8, 16, 32)),
  status text not null default 'inscricoes' check (status in ('inscricoes', 'andamento', 'encerrado', 'cancelado')),
  level_ids text not null default '',
  champion bigint references geobr_tour.players(id),
  created_by bigint references geobr_tour.players(id),
  created_at timestamptz not null default now());
create table if not exists geobr_tour.requests (
  id bigserial primary key,
  gdps_account bigint not null,
  gdps_name text not null,
  category text not null check (category in ('geral', 'gamemode', 'creator')),
  gamemode text,
  status text not null default 'pendente' check (status in ('pendente', 'aprovado', 'recusado')),
  tournament_id bigint references geobr_tour.tournaments(id),
  decided_by bigint references geobr_tour.players(id),
  created_at timestamptz not null default now());
create table if not exists geobr_tour.entries (
  tournament_id bigint not null references geobr_tour.tournaments(id),
  player_id bigint not null references geobr_tour.players(id),
  match_rating integer not null default 0,
  removed boolean not null default false,
  primary key (tournament_id, player_id));
create table if not exists geobr_tour.matches (
  id bigserial primary key,
  tournament_id bigint not null references geobr_tour.tournaments(id),
  round integer not null,
  slot integer not null,
  p1 bigint references geobr_tour.players(id),
  p2 bigint references geobr_tour.players(id),
  level_id bigint,
  winner bigint references geobr_tour.players(id),
  score1 integer not null default 0,
  score2 integer not null default 0,
  status text not null default 'aguardando' check (status in ('aguardando', 'ao_vivo', 'encerrada')),
  unique (tournament_id, round, slot));
create table if not exists geobr_tour.live (
  match_id bigint not null references geobr_tour.matches(id),
  player_id bigint not null references geobr_tour.players(id),
  percent integer not null default 0,
  best integer not null default 0,
  attempts integer not null default 0,
  updated_at timestamptz not null default now(),
  primary key (match_id, player_id));
create table if not exists geobr_tour.chat (
  id bigserial primary key,
  scope text not null check (char_length(scope) <= 40),
  player_id bigint references geobr_tour.players(id),
  name text not null,
  body text not null check (char_length(body) between 1 and 160),
  created_at timestamptz not null default now());
create index if not exists geobr_tour_chat_scope on geobr_tour.chat(scope, id);
create table if not exists geobr_tour.trophies (
  id bigserial primary key,
  player_id bigint not null references geobr_tour.players(id),
  tournament_id bigint not null references geobr_tour.tournaments(id),
  place integer not null,
  created_at timestamptz not null default now(),
  unique (player_id, tournament_id));
do $$ declare t text; begin
 foreach t in array array['players','sessions','tournaments','requests','entries','matches','live','chat','trophies'] loop
  execute format('alter table geobr_tour.%I enable row level security', t);
  execute format('revoke all on geobr_tour.%I from public, anon, authenticated', t);
 end loop;
end $$;

-- helpers ------------------------------------------------------------------
create or replace function geobr_tour.gdps_ok(p_account bigint, p_gjp2 text) returns text
language sql stable security definer set search_path = '' as $$
 select a.username from geobr_gdps.accounts a
 where a.account_id = p_account and not a.is_banned and coalesce(p_gjp2, '') <> ''
   and a.gjp2_hash is not null and extensions.crypt(p_gjp2, a.gjp2_hash) = a.gjp2_hash
$$;
create or replace function geobr_tour.me(p_token text) returns geobr_tour.players
language plpgsql stable security definer set search_path = '' as $$
declare p geobr_tour.players;
begin
 select pl.* into p from geobr_tour.sessions s join geobr_tour.players pl on pl.id = s.player_id
 where s.token_hash = encode(extensions.digest(coalesce(p_token, ''), 'sha256'), 'hex') and s.expires_at > now();
 if p.id is null then raise exception 'Sessao expirada: entre de novo'; end if;
 return p;
end $$;
create or replace function geobr_tour.new_session(p_player bigint) returns text
language plpgsql security definer set search_path = '' as $$
declare tok text = encode(extensions.gen_random_bytes(24), 'hex');
begin
 insert into geobr_tour.sessions values (encode(extensions.digest(tok, 'sha256'), 'hex'), p_player, now() + interval '30 days');
 return tok;
end $$;
create or replace function geobr_tour.player_json(p geobr_tour.players) returns jsonb
language sql stable set search_path = '' as $$
 select jsonb_build_object('id', p.id, 'name', p.name, 'role', p.role, 'rating', p.rating, 'trophies', p.trophies, 'gdps_name', p.gdps_name)
$$;
-- Puts a registered player in the first free bracket slot of an open tournament of the game.
create or replace function geobr_tour.place(p_player bigint, p_category text, p_gamemode text) returns bigint
language plpgsql security definer set search_path = '' as $$
declare t geobr_tour.tournaments; m geobr_tour.matches;
begin
 for t in select * from geobr_tour.tournaments where status = 'inscricoes' and category = p_category
   and (p_category <> 'gamemode' or gamemode = p_gamemode) order by created_at loop
  if exists (select 1 from geobr_tour.entries where tournament_id = t.id and player_id = p_player and not removed) then return t.id; end if;
  select * into m from geobr_tour.matches where tournament_id = t.id and round = 1 and (p1 is null or p2 is null) order by slot limit 1 for update;
  if m.id is null then continue; end if;
  if m.p1 is null then update geobr_tour.matches set p1 = p_player where id = m.id; else update geobr_tour.matches set p2 = p_player where id = m.id; end if;
  insert into geobr_tour.entries(tournament_id, player_id) values (t.id, p_player)
   on conflict (tournament_id, player_id) do update set removed = false, match_rating = 0;
  return t.id;
 end loop;
 return null;
end $$;
-- Approved requests of registered players still without a tournament.
create or replace function geobr_tour.place_waiting() returns void
language plpgsql security definer set search_path = '' as $$
declare r record; tid bigint;
begin
 for r in select q.id, q.category, q.gamemode, p.id pid from geobr_tour.requests q join geobr_tour.players p on p.gdps_account = q.gdps_account
   where q.status = 'aprovado' and q.tournament_id is null order by q.created_at loop
  tid = geobr_tour.place(r.pid, r.category, r.gamemode);
  if tid is not null then update geobr_tour.requests set tournament_id = tid where id = r.id; end if;
 end loop;
end $$;
create or replace function geobr_tour.staff(p_token text) returns geobr_tour.players
language plpgsql stable security definer set search_path = '' as $$
declare p geobr_tour.players = geobr_tour.me(p_token);
begin
 if p.role not in ('staff', 'owner') then raise exception 'Apenas a Staff'; end if;
 return p;
end $$;
revoke all on all functions in schema geobr_tour from public, anon, authenticated;

-- public API -------------------------------------------------------------
create or replace function public.geobr_tour_request(p_account bigint, p_gjp2 text, p_category text, p_gamemode text)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare uname text = geobr_tour.gdps_ok(p_account, p_gjp2);
begin
 if uname is null then raise exception 'Entre na sua conta do GDPS GeoBR primeiro'; end if;
 if p_category not in ('geral', 'gamemode', 'creator') then raise exception 'Escolha o jogo'; end if;
 if p_category = 'gamemode' and coalesce(p_gamemode, '') not in ('Cubo', 'Nave', 'Bola', 'UFO', 'Wave', 'Robo', 'Aranha', 'Swing') then raise exception 'Escolha o gamemode'; end if;
 if exists (select 1 from geobr_tour.requests where gdps_account = p_account and status = 'pendente') then raise exception 'Voce ja tem um pedido esperando a Staff'; end if;
 insert into geobr_tour.requests(gdps_account, gdps_name, category, gamemode) values (p_account, uname, p_category, case when p_category = 'gamemode' then p_gamemode end);
 return public.geobr_tour_mine(p_account, p_gjp2);
end $$;

create or replace function public.geobr_tour_mine(p_account bigint, p_gjp2 text)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare uname text = geobr_tour.gdps_ok(p_account, p_gjp2);
begin
 if uname is null then raise exception 'Entre na sua conta do GDPS GeoBR primeiro'; end if;
 return jsonb_build_object('gdps_name', uname,
  'registered', exists (select 1 from geobr_tour.players where gdps_account = p_account),
  'requests', coalesce((select jsonb_agg(jsonb_build_object('id', id, 'category', category, 'gamemode', gamemode, 'status', status, 'tournament_id', tournament_id, 'created_at', created_at) order by id desc)
    from geobr_tour.requests where gdps_account = p_account), '[]'::jsonb));
end $$;

create or replace function public.geobr_tour_register(p_account bigint, p_gjp2 text, p_name text, p_password text)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare uname text = geobr_tour.gdps_ok(p_account, p_gjp2); p geobr_tour.players; owner_acc bigint;
begin
 if uname is null then raise exception 'Entre na sua conta do GDPS GeoBR primeiro'; end if;
 if exists (select 1 from geobr_tour.players where gdps_account = p_account) then raise exception 'Voce ja tem conta: use Entrar'; end if;
 select owner_account into owner_acc from geobr_private.natal_config where id = 1;
 if p_account is distinct from owner_acc and not exists (select 1 from geobr_tour.requests where gdps_account = p_account and status = 'aprovado') then
  raise exception 'Espere a Staff aprovar seu pedido';
 end if;
 if btrim(coalesce(p_name, '')) !~ '^[A-Za-z0-9_ ]{3,20}$' then raise exception 'Nome: 3 a 20 letras, numeros ou _'; end if;
 if char_length(coalesce(p_password, '')) < 6 then raise exception 'Senha: pelo menos 6 caracteres'; end if;
 if exists (select 1 from geobr_tour.players where lower(name) = lower(btrim(p_name))) then raise exception 'Esse nome ja existe'; end if;
 insert into geobr_tour.players(gdps_account, gdps_name, name, pass_hash, role)
 values (p_account, uname, btrim(p_name), extensions.crypt(p_password, extensions.gen_salt('bf', 8)), case when p_account = owner_acc then 'owner' else 'player' end)
 returning * into p;
 perform geobr_tour.place_waiting();
 return jsonb_build_object('token', geobr_tour.new_session(p.id), 'me', geobr_tour.player_json(p));
end $$;

create or replace function public.geobr_tour_login(p_name text, p_password text)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare p geobr_tour.players;
begin
 select * into p from geobr_tour.players where lower(name) = lower(btrim(coalesce(p_name, '')));
 if p.id is null or extensions.crypt(coalesce(p_password, ''), p.pass_hash) <> p.pass_hash then raise exception 'Nome ou senha errados'; end if;
 return jsonb_build_object('token', geobr_tour.new_session(p.id), 'me', geobr_tour.player_json(p));
end $$;

create or replace function public.geobr_tour_home(p_token text)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare p geobr_tour.players; pid bigint;
begin
 if coalesce(p_token, '') <> '' then begin p = geobr_tour.me(p_token); exception when others then p = null; end; end if;
 pid = p.id;
 return jsonb_build_object(
  'me', case when pid is null then null else geobr_tour.player_json(p) end,
  'tournaments', coalesce((select jsonb_agg(jsonb_build_object('id', t.id, 'name', t.name, 'category', t.category, 'gamemode', t.gamemode, 'size', t.size, 'status', t.status,
     'players', (select count(*) from geobr_tour.entries e where e.tournament_id = t.id and not e.removed),
     'mine', exists (select 1 from geobr_tour.entries e where e.tournament_id = t.id and e.player_id = pid and not e.removed),
     'live', exists (select 1 from geobr_tour.matches m where m.tournament_id = t.id and m.status = 'ao_vivo'),
     'champion', (select name from geobr_tour.players where id = t.champion)) order by t.status = 'encerrado', t.created_at desc)
    from geobr_tour.tournaments t where t.status <> 'cancelado'), '[]'::jsonb),
  'live', coalesce((select jsonb_agg(jsonb_build_object('match', m.id, 'tournament', t.name, 'round', m.round,
     'p1', (select name from geobr_tour.players where id = m.p1), 'p2', (select name from geobr_tour.players where id = m.p2)))
    from geobr_tour.matches m join geobr_tour.tournaments t on t.id = m.tournament_id where m.status = 'ao_vivo'), '[]'::jsonb));
end $$;

create or replace function public.geobr_tour_tournament(p_id bigint)
returns jsonb language sql stable security definer set search_path = '' as $$
 select jsonb_build_object('tournament', to_jsonb(t) - 'created_by',
  'matches', coalesce((select jsonb_agg(jsonb_build_object('id', m.id, 'round', m.round, 'slot', m.slot, 'level_id', m.level_id, 'status', m.status,
     'score1', m.score1, 'score2', m.score2, 'winner', m.winner,
     'p1', (select jsonb_build_object('id', p.id, 'name', p.name, 'rating', e.match_rating) from geobr_tour.players p left join geobr_tour.entries e on e.player_id = p.id and e.tournament_id = t.id where p.id = m.p1),
     'p2', (select jsonb_build_object('id', p.id, 'name', p.name, 'rating', e.match_rating) from geobr_tour.players p left join geobr_tour.entries e on e.player_id = p.id and e.tournament_id = t.id where p.id = m.p2))
    order by m.round, m.slot) from geobr_tour.matches m where m.tournament_id = t.id), '[]'::jsonb))
 from geobr_tour.tournaments t where t.id = p_id
$$;

create or replace function public.geobr_tour_live(p_match bigint, p_after bigint)
returns jsonb language sql stable security definer set search_path = '' as $$
 select jsonb_build_object('match', jsonb_build_object('id', m.id, 'status', m.status, 'level_id', m.level_id, 'round', m.round, 'tournament', t.name,
   'p1', (select name from geobr_tour.players where id = m.p1), 'p2', (select name from geobr_tour.players where id = m.p2), 'p1_id', m.p1, 'p2_id', m.p2,
   'score1', m.score1, 'score2', m.score2, 'winner', m.winner),
  'live', coalesce((select jsonb_agg(jsonb_build_object('player', l.player_id, 'percent', l.percent, 'best', l.best, 'attempts', l.attempts,
     'fresh', l.updated_at > now() - interval '15 seconds')) from geobr_tour.live l where l.match_id = m.id), '[]'::jsonb),
  'chat', coalesce((select jsonb_agg(jsonb_build_object('id', c.id, 'name', c.name, 'body', c.body) order by c.id)
    from (select * from geobr_tour.chat where scope = 'm' || m.id and id > coalesce(p_after, 0) order by id desc limit 40) c), '[]'::jsonb))
 from geobr_tour.matches m join geobr_tour.tournaments t on t.id = m.tournament_id where m.id = p_match
$$;

-- The player's game reports progress while playing the match level (any match they are in, not finished).
create or replace function public.geobr_tour_push(p_token text, p_level bigint, p_percent integer, p_died boolean)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare p geobr_tour.players = geobr_tour.me(p_token); m geobr_tour.matches;
begin
 select * into m from geobr_tour.matches where level_id = p_level and status <> 'encerrada' and (p1 = p.id or p2 = p.id) order by status = 'ao_vivo' desc, id limit 1;
 if m.id is null then return jsonb_build_object('tracked', false); end if;
 insert into geobr_tour.live(match_id, player_id, percent, best, attempts) values (m.id, p.id, greatest(0, least(100, p_percent)), greatest(0, least(100, p_percent)), case when p_died then 1 else 0 end)
 on conflict (match_id, player_id) do update set percent = excluded.percent, best = greatest(geobr_tour.live.best, excluded.percent),
  attempts = geobr_tour.live.attempts + case when p_died then 1 else 0 end, updated_at = now();
 return jsonb_build_object('tracked', true, 'match', m.id);
end $$;

create or replace function public.geobr_tour_chat_send(p_token text, p_scope text, p_text text)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare p geobr_tour.players = geobr_tour.me(p_token);
begin
 if btrim(coalesce(p_text, '')) = '' then raise exception 'Mensagem vazia'; end if;
 if (select count(*) from geobr_tour.chat where player_id = p.id and created_at > now() - interval '10 seconds') >= 3 then raise exception 'Calma: espere uns segundos'; end if;
 insert into geobr_tour.chat(scope, player_id, name, body) values (left(p_scope, 40), p.id, p.name, left(btrim(p_text), 160));
 return jsonb_build_object('ok', true);
end $$;

create or replace function public.geobr_tour_ranking()
returns jsonb language sql stable security definer set search_path = '' as $$
 select jsonb_build_object('players', coalesce((select jsonb_agg(x) from (select jsonb_build_object('name', name, 'rating', rating, 'trophies', trophies) x
   from geobr_tour.players order by trophies desc, rating desc limit 50) s), '[]'::jsonb),
  'trophies', coalesce((select jsonb_agg(jsonb_build_object('name', p.name, 'tournament', t.name, 'place', tr.place) order by tr.created_at desc)
   from geobr_tour.trophies tr join geobr_tour.players p on p.id = tr.player_id join geobr_tour.tournaments t on t.id = tr.tournament_id), '[]'::jsonb))
$$;

-- Staff ------------------------------------------------------------------
create or replace function public.geobr_tour_staff(p_token text, p_action text, p_payload jsonb)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare s geobr_tour.players = geobr_tour.staff(p_token); t geobr_tour.tournaments; m geobr_tour.matches; q geobr_tour.requests;
 r int; k int; rounds int; w bigint; l bigint; nxt bigint; tid bigint; target geobr_tour.players;
begin
 if p_action = 'create' then
  insert into geobr_tour.tournaments(name, category, gamemode, size, level_ids, created_by)
  values (btrim(p_payload->>'name'), p_payload->>'category', case when p_payload->>'category' = 'gamemode' then p_payload->>'gamemode' end,
   (p_payload->>'size')::int, coalesce(p_payload->>'levels', ''), s.id) returning * into t;
  rounds = round(ln(t.size) / ln(2))::int;
  for r in 1..rounds loop
   for k in 0..(t.size / power(2, r)::int - 1) loop
    insert into geobr_tour.matches(tournament_id, round, slot) values (t.id, r, k);
   end loop;
  end loop;
  perform geobr_tour.place_waiting();
  return jsonb_build_object('ok', true, 'id', t.id);
 elsif p_action = 'requests' then
  return jsonb_build_object('requests', coalesce((select jsonb_agg(jsonb_build_object('id', id, 'gdps_name', gdps_name, 'category', category, 'gamemode', gamemode, 'created_at', created_at) order by id)
   from geobr_tour.requests where status = 'pendente'), '[]'::jsonb));
 elsif p_action = 'decide' then
  update geobr_tour.requests set status = case when (p_payload->>'approve')::boolean then 'aprovado' else 'recusado' end, decided_by = s.id
  where id = (p_payload->>'id')::bigint and status = 'pendente' returning * into q;
  if q.id is null then raise exception 'Pedido nao encontrado'; end if;
  perform geobr_tour.place_waiting();
  return jsonb_build_object('ok', true);
 elsif p_action = 'set_level' then
  update geobr_tour.matches set level_id = nullif((p_payload->>'level_id')::bigint, 0) where id = (p_payload->>'match')::bigint and status <> 'encerrada';
  return jsonb_build_object('ok', true);
 elsif p_action = 'set_levels' then
  update geobr_tour.tournaments set level_ids = coalesce(p_payload->>'levels', '') where id = (p_payload->>'tournament')::bigint;
  return jsonb_build_object('ok', true);
 elsif p_action = 'start' then
  update geobr_tour.tournaments set status = 'andamento' where id = (p_payload->>'tournament')::bigint and status = 'inscricoes';
  return jsonb_build_object('ok', true);
 elsif p_action = 'live' then
  update geobr_tour.matches set status = case when (p_payload->>'on')::boolean then 'ao_vivo' else 'aguardando' end
  where id = (p_payload->>'match')::bigint and status <> 'encerrada' and p1 is not null and p2 is not null;
  return jsonb_build_object('ok', true);
 elsif p_action = 'result' then
  select * into m from geobr_tour.matches where id = (p_payload->>'match')::bigint for update;
  if m.id is null or m.status = 'encerrada' or m.p1 is null or m.p2 is null then raise exception 'Partida sem os dois jogadores ou ja encerrada'; end if;
  w = case when (p_payload->>'winner')::int = 2 then m.p2 else m.p1 end; l = case when w = m.p1 then m.p2 else m.p1 end;
  update geobr_tour.matches set winner = w, score1 = coalesce((p_payload->>'score1')::int, 0), score2 = coalesce((p_payload->>'score2')::int, 0), status = 'encerrada' where id = m.id;
  -- Match rating (this tournament): winner +25, loser -10 (never below 0).
  update geobr_tour.entries set match_rating = match_rating + 25 where tournament_id = m.tournament_id and player_id = w;
  update geobr_tour.entries set match_rating = greatest(0, match_rating - 10) where tournament_id = m.tournament_id and player_id = l;
  select * into t from geobr_tour.tournaments where id = m.tournament_id;
  update geobr_tour.tournaments set status = 'andamento' where id = t.id and status = 'inscricoes';
  rounds = round(ln(t.size) / ln(2))::int;
  if m.round < rounds then
   if m.slot % 2 = 0 then update geobr_tour.matches set p1 = w where tournament_id = t.id and round = m.round + 1 and slot = m.slot / 2;
   else update geobr_tour.matches set p2 = w where tournament_id = t.id and round = m.round + 1 and slot = m.slot / 2; end if;
   -- Tournament rating: losing in round r of R gives a little less the earlier it is.
   update geobr_tour.players set rating = greatest(0, rating - greatest(2, 10 - m.round * 2)) where id = l;
  else
   -- Final: champion and runner-up get trophies and tournament rating.
   update geobr_tour.tournaments set status = 'encerrado', champion = w where id = t.id;
   update geobr_tour.players set rating = rating + 50, trophies = trophies + 1 where id = w;
   update geobr_tour.players set rating = rating + 20, trophies = trophies + 1 where id = l;
   insert into geobr_tour.trophies(player_id, tournament_id, place) values (w, t.id, 1), (l, t.id, 2) on conflict do nothing;
  end if;
  return jsonb_build_object('ok', true);
 elsif p_action = 'remove' then
  update geobr_tour.entries set removed = true where tournament_id = (p_payload->>'tournament')::bigint and player_id = (p_payload->>'player')::bigint;
  update geobr_tour.matches set p1 = case when p1 = (p_payload->>'player')::bigint then null else p1 end, p2 = case when p2 = (p_payload->>'player')::bigint then null else p2 end
  where tournament_id = (p_payload->>'tournament')::bigint and status <> 'encerrada';
  return jsonb_build_object('ok', true);
 elsif p_action = 'cancel' then
  update geobr_tour.tournaments set status = 'cancelado' where id = (p_payload->>'tournament')::bigint;
  return jsonb_build_object('ok', true);
 elsif p_action = 'set_role' then
  if s.role <> 'owner' then raise exception 'Apenas o dono escolhe a Staff'; end if;
  update geobr_tour.players set role = case when p_payload->>'role' = 'staff' then 'staff' else 'player' end
  where lower(name) = lower(btrim(p_payload->>'name')) and role <> 'owner' returning * into target;
  if target.id is null then raise exception 'Jogador nao encontrado'; end if;
  return jsonb_build_object('ok', true, 'role', target.role);
 elsif p_action = 'staff_list' then
  return jsonb_build_object('staff', coalesce((select jsonb_agg(jsonb_build_object('name', name, 'role', role)) from geobr_tour.players where role <> 'player'), '[]'::jsonb));
 end if;
 raise exception 'Acao desconhecida';
end $$;

do $$ declare f text; begin
 foreach f in array array['geobr_tour_request(bigint, text, text, text)', 'geobr_tour_mine(bigint, text)', 'geobr_tour_register(bigint, text, text, text)',
  'geobr_tour_login(text, text)', 'geobr_tour_home(text)', 'geobr_tour_tournament(bigint)', 'geobr_tour_live(bigint, bigint)',
  'geobr_tour_push(text, bigint, integer, boolean)', 'geobr_tour_chat_send(text, text, text)', 'geobr_tour_ranking()', 'geobr_tour_staff(text, text, jsonb)'] loop
  execute 'revoke all on function public.' || f || ' from public';
  execute 'grant execute on function public.' || f || ' to anon, authenticated';
 end loop;
end $$;
