# Sticks! sign-in helper (auth.sticks.party)

A small Cloudflare Worker that runs the "Continue with Google" round trip for
sticks.party, so Google's screen shows the Sticks! domain.

- `GET /google/login?return_to=<url>` sends the browser to Google.
- `GET /google/callback` takes Google's answer and sends the browser back to
  `return_to` with Google's `id_token` in the URL fragment.

The page at `return_to` (the site's `/auth/callback/`) then signs in with
Supabase: `supabase.auth.signInWithIdToken({ provider: 'google', token })`.

Rules it keeps:

1. `return_to` must be on an origin listed in `ALLOWED_ORIGINS`, matched exactly.
2. The login is bound to the browser that started it, with a random value held
   both in the OAuth state and in a `__Host-` cookie.
3. The token travels only in the URL fragment, which browsers never send to a
   server or put in a Referer header. No error path redirects.

## Test

    npm test

Node only, no network.

## Deploy

    CLOUDFLARE_ACCOUNT_ID=<the account that hosts sticks.party> npx wrangler deploy
    npx wrangler secret put GOOGLE_CLIENT_ID
    npx wrangler secret put GOOGLE_CLIENT_SECRET

`wrangler.toml` attaches the custom domain `auth.sticks.party` and holds no
account id, so set `CLOUDFLARE_ACCOUNT_ID` when more than one account is
signed in. The Google client must list
`https://auth.sticks.party/google/callback` as an authorized redirect URI.

## When sign-in fails

The browser is sent to `https://sticks.party/auth/callback/#error=<code>&provider=<google or apple>`, a
fixed address that never comes from the request. The site's page shows the
message. Codes: `expired` (the sign-in took too long or started in another
browser), `denied` (Google reported an error or the person cancelled),
`not_allowed` (the return address is not one of ours), `google_down` (Google
did not answer), `apple_down` (Apple reported a failure of its own). Unknown paths still answer 404 as JSON.

## Sign in with Apple

`GET /apple/login?return_to=<url>&nonce=<sha256 hex, optional>` sends the
browser to Apple. Apple posts the `id_token` to `POST /apple/callback`
(`response_mode=form_post`), and the Worker returns the browser to
`return_to` with `id_token=...&provider=apple` in the fragment, plus `name=`
on a person's first sign-in. The site then calls Supabase
`signInWithIdToken({ provider: 'apple', token, nonce })`.

It needs no key or secret. The Worker only carries the token, and Supabase checks
its signature and audience. The flow is bound to the browser with its own
cookie, which has to be `SameSite=None` because Apple's POST is cross-site.

The routes answer 404 until `APPLE_CLIENT_ID` (the Services ID) is set under
`[vars]` in `wrangler.toml`. At Apple, the Services ID needs the domain
`auth.sticks.party` and the return URL
`https://auth.sticks.party/apple/callback`.
