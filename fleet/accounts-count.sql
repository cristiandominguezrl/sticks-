-- For the accounts database (Supabase): how many accounts were made each day, and nothing else about
-- them. Answers only to the key whose SHA-256 is kept in private.launch_key; the fleet worker has the
-- key as its secret ACCOUNTS_COUNT_KEY.
create schema if not exists private;
create table if not exists private.launch_key (one boolean primary key default true check (one), hash text not null);
revoke all on private.launch_key from public, anon, authenticated;
create or replace function public.launch_accounts(key text)
returns table (day date, n bigint) language plpgsql stable security definer set search_path = '' as $$
begin
  if not exists (select 1 from private.launch_key k where k.hash = encode(sha256(convert_to(launch_accounts.key, 'UTF8')), 'hex')) then
    raise exception 'no' using errcode = '42501';
  end if;
  return query select (u.created_at at time zone 'America/Los_Angeles')::date, count(*) from auth.users u group by 1 order by 1;
end $$;
revoke all on function public.launch_accounts(text) from public, authenticated;
grant execute on function public.launch_accounts(text) to anon;
