# Sticks! accounts backend (Supabase)

Optional accounts for sticks.party and the phone app. Control of a stick never
depends on an account.

- `profiles`: one row per account, made on sign-up. All fields are optional
  and readable only by their owner: `display_name` (60), `phone`, `location`
  (80, typed by the person), `newsletter_opt_in` (off by default) and
  `newsletter_opt_in_at` (stamped by the database when the choice changes).
- Storage bucket `avatars`: private, one file per person at `<user id>/avatar`,
  JPEG, PNG or WebP, 2 MB at most. Only the owner can read or change it.
- Edge Function `delete-account`: removes the caller's picture, then the
  account. Everything else cascades.
- A daily `pg_cron` job calls `rpc/ping` so the Free project stays active.

The schema is applied through Supabase migrations; `functions/` holds the
source of the deployed function.

## Sticks linked to the account

`delete-account` first asks the fleet server to unlink the person's sticks
(`POST https://sticks.party/fleet/forget-me` with the person's own token,
see `functions/delete-account/fleet.ts`). If that does not answer ok, the
function stops with 502 and deletes nothing, so the person can try again.
Deletions therefore depend on the fleet server's linking routes being up.

## Sign in with Apple and account deletion

Apple wants its link ended when an account is deleted. The app asks the person
to confirm with Apple right before deleting and sends the fresh code as
`{ "apple_code": "..." }`; `delete-account` trades it for a token and revokes
it (`functions/delete-account/apple.ts`). Nothing from Apple is stored. It needs
two function secrets from a "Sign in with Apple" key: `APPLE_KEY_ID` and
`APPLE_PRIVATE_KEY`. Without them, or without a code, the account is still
deleted and the answer says `apple: "not_revoked"`.

Tests: `node --test infrastructure/supabase/functions/delete-account/*.test.mjs`
