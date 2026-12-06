-- Login direto pela conta do GDPS: jogadores ja cadastrados entram sem senha,
-- e o dono do GDPS (natal_config.owner_account) vira Owner da Copa no primeiro acesso.
create or replace function public.geobr_tour_login_gdps(p_account bigint, p_gjp2 text)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare uname text = geobr_tour.gdps_ok(p_account, p_gjp2); p geobr_tour.players; owner_acc bigint; nm text;
begin
 if uname is null then raise exception 'Entre na sua conta do GDPS GeoBR primeiro'; end if;
 select * into p from geobr_tour.players where gdps_account = p_account;
 if p.id is null then
  select owner_account into owner_acc from geobr_private.natal_config where id = 1;
  if p_account is distinct from owner_acc then return jsonb_build_object('registered', false); end if;
  nm = left(regexp_replace(uname, '[^A-Za-z0-9_ ]', '', 'g'), 20);
  if char_length(nm) < 3 then nm = 'Dono GeoBR'; end if;
  if exists (select 1 from geobr_tour.players where lower(name) = lower(nm)) then nm = left(nm, 16) || ' ' || (p_account % 1000)::text; end if;
  insert into geobr_tour.players(gdps_account, gdps_name, name, pass_hash, role)
  values (p_account, uname, nm, extensions.crypt(encode(extensions.gen_random_bytes(18), 'hex'), extensions.gen_salt('bf', 8)), 'owner') returning * into p;
 end if;
 return jsonb_build_object('registered', true, 'token', geobr_tour.new_session(p.id), 'me', geobr_tour.player_json(p));
end $$;
revoke all on function public.geobr_tour_login_gdps(bigint, text) from public;
grant execute on function public.geobr_tour_login_gdps(bigint, text) to anon, authenticated;
