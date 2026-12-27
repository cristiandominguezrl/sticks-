// Google and Apple sign-in helper at auth.sticks.party. The entry point is
// index.js; this module holds the logic so tests can inject fetch.
//
// /google/login?return_to=<url> starts the Google OAuth code flow and
// /google/callback finishes it, handing Google's id_token back to the site's
// /auth/callback/ page, which signs in with Supabase signInWithIdToken.
//
// Three rules keep the token from going anywhere else:
// 1. return_to is parsed with new URL() and its origin must equal one entry
//    of ALLOWED_ORIGINS exactly (no prefix matching).
// 2. The flow is bound to the browser that started it: a random nonce rides
//    in the OAuth state and in a __Host- cookie on auth.sticks.party, and the
//    callback refuses unless both match. The cookie is cleared on success.
// 3. The token is delivered in the URL fragment, which browsers never send to
//    a server or put in a Referer header.
//
// A failed sign-in sends the browser to one fixed page on the site,
// ERROR_PAGE, with a short code in the fragment (expired, denied, not_allowed,
// google_down or apple_down) and the provider. That address never comes from the request, and no error
// path touches a token, so no error path can carry one anywhere.

const REDIRECT_URI = 'https://auth.sticks.party/google/callback';
const GOOGLE_AUTH_URL = 'https://accounts.google.com/o/oauth2/v2/auth';
const GOOGLE_TOKEN_URL = 'https://oauth2.googleapis.com/token';

export const ERROR_PAGE = 'https://sticks.party/auth/callback/';
export const NONCE_COOKIE = '__Host-sticks_oauth';
const NONCE_MAX_AGE_S = 600;
const NONCE_BYTES = 32;

// Sign in with Apple. Apple hands the id_token straight to the callback in a
// form POST (response_mode=form_post, which Apple requires when the name or
// email is asked for), so there is no code exchange, no key and no secret.
// The Worker only carries the token; Supabase checks its signature and that
// it was issued for our Services ID. The routes answer 404 until
// APPLE_CLIENT_ID (the Services ID) is set.
const APPLE_REDIRECT_URI = 'https://auth.sticks.party/apple/callback';
const APPLE_AUTH_URL = 'https://appleid.apple.com/auth/authorize';
export const APPLE_COOKIE = '__Host-sticks_apple';
const APPLE_MAX_BODY_BYTES = 16384;
const NAME_MAX_CHARS = 60;
const LOCAL_HOSTS = new Set(['localhost', '127.0.0.1', '[::1]']);

function base64UrlEncodeBytes(bytes) {
  let binary = '';
  for (const byte of bytes) binary += String.fromCharCode(byte);
  return btoa(binary).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
}

function base64UrlDecodeToString(value) {
  if (typeof value !== 'string' || !/^[A-Za-z0-9_-]+$/.test(value)) {
    throw new Error('not base64url');
  }
  const padded = value.replace(/-/g, '+').replace(/_/g, '/') + '='.repeat((4 - (value.length % 4)) % 4);
  const binary = atob(padded);
  const bytes = Uint8Array.from(binary, (ch) => ch.charCodeAt(0));
  return new TextDecoder('utf-8', { fatal: true }).decode(bytes);
}

function encodeState(state) {
  return base64UrlEncodeBytes(new TextEncoder().encode(JSON.stringify(state)));
}

function decodeState(param) {
  const state = JSON.parse(base64UrlDecodeToString(param));
  if (!state || typeof state !== 'object') throw new Error('state is not an object');
  return state;
}

function newNonce() {
  const bytes = new Uint8Array(NONCE_BYTES);
  crypto.getRandomValues(bytes);
  return base64UrlEncodeBytes(bytes);
}

function allowedOriginSet(allowedOrigins) {
  return new Set(
    String(allowedOrigins || '')
      .split(',')
      .map((origin) => origin.trim())
      .filter(Boolean),
  );
}

// Returns { url } for a return_to the site may receive the token at, or
// { status, message } explaining the refusal: 400 when it is not a usable
// URL, 403 when it is a URL on an origin we do not own.
export function checkReturnTo(value, allowedOrigins) {
  if (typeof value !== 'string' || !value) {
    return { status: 400, message: 'Missing return_to parameter' };
  }
  let url;
  try {
    url = new URL(value);
  } catch {
    return { status: 400, message: 'Malformed return_to' };
  }
  const isLocalHttp = url.protocol === 'http:' && LOCAL_HOSTS.has(url.hostname);
  if (url.protocol !== 'https:' && !isLocalHttp) {
    return { status: 400, message: 'return_to must be https' };
  }
  if (url.username || url.password) {
    return { status: 400, message: 'Malformed return_to' };
  }
  if (!allowedOriginSet(allowedOrigins).has(url.origin)) {
    return { status: 403, message: 'Invalid return_to origin' };
  }
  return { url };
}

function readCookie(request, name) {
  const header = request.headers.get('Cookie');
  if (!header) return null;
  for (const part of header.split(';')) {
    const eq = part.indexOf('=');
    if (eq === -1) continue;
    if (part.slice(0, eq).trim() === name) return part.slice(eq + 1).trim();
  }
  return null;
}

function nonceCookie(value, maxAge) {
  return `${NONCE_COOKIE}=${value}; Path=/; Secure; HttpOnly; SameSite=Lax; Max-Age=${maxAge}`;
}

// Apple's callback is a POST from appleid.apple.com, a cross-site request, and
// browsers leave SameSite=Lax cookies out of those. So this cookie alone is
// SameSite=None. It holds only the random value that the state must match.
function appleCookie(value, maxAge) {
  return `${APPLE_COOKIE}=${value}; Path=/; Secure; HttpOnly; SameSite=None; Max-Age=${maxAge}`;
}

function constantTimeEqual(a, b) {
  if (typeof a !== 'string' || typeof b !== 'string' || !a || a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i += 1) diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return diff === 0;
}

function errorResponse(status, message) {
  return new Response(JSON.stringify({ error: message }), {
    status,
    headers: {
      'Content-Type': 'application/json',
      'Cache-Control': 'no-store',
    },
  });
}

// provider tells the page which sign-in failed, so it need not guess.
function errorRedirect(code, provider = 'google') {
  return redirectResponse(`${ERROR_PAGE}#error=${code}&provider=${provider}`);
}

function redirectResponse(location, cookie) {
  const headers = new Headers({
    Location: location,
    'Cache-Control': 'no-store',
    'Referrer-Policy': 'no-referrer',
  });
  if (cookie) headers.append('Set-Cookie', cookie);
  return new Response(null, { status: 302, headers });
}

function withTokenInFragment(returnTo, idToken, provider = 'google', name = '') {
  const url = new URL(returnTo);
  const existing = url.hash ? url.hash.slice(1) : '';
  let token = `id_token=${encodeURIComponent(idToken)}&provider=${provider}`;
  if (name) token += `&name=${encodeURIComponent(name)}`;
  url.hash = existing ? `${existing}&${token}` : token;
  return url.href;
}

async function handleLogin(request, env) {
  const url = new URL(request.url);
  // searchParams.get already percent-decodes once; decoding again would
  // corrupt an encoded redirect_to inside return_to.
  const checked = checkReturnTo(url.searchParams.get('return_to'), env.ALLOWED_ORIGINS);
  if (!checked.url) return errorRedirect('not_allowed');

  const nonce = newNonce();
  const state = encodeState({ return_to: checked.url.href, nonce });

  const params = new URLSearchParams({
    client_id: env.GOOGLE_CLIENT_ID,
    redirect_uri: REDIRECT_URI,
    response_type: 'code',
    scope: 'openid email profile',
    state,
    prompt: 'select_account',
  });

  return redirectResponse(`${GOOGLE_AUTH_URL}?${params}`, nonceCookie(nonce, NONCE_MAX_AGE_S));
}

async function handleCallback(request, env, fetchImpl) {
  const url = new URL(request.url);
  const code = url.searchParams.get('code');
  const stateParam = url.searchParams.get('state');
  const error = url.searchParams.get('error');

  if (error) {
    return errorRedirect('denied');
  }

  if (!code || !stateParam) {
    return errorRedirect('expired');
  }

  let state;
  try {
    state = decodeState(stateParam);
  } catch {
    return errorRedirect('expired');
  }

  // Bind the flow to this browser before the code is redeemed: the state
  // nonce must match the cookie set when this browser started the login.
  const cookieNonce = readCookie(request, NONCE_COOKIE);
  if (!cookieNonce || !constantTimeEqual(cookieNonce, state.nonce)) {
    return errorRedirect('expired');
  }

  const checked = checkReturnTo(state.return_to, env.ALLOWED_ORIGINS);
  if (!checked.url) {
    return errorRedirect('not_allowed');
  }

  let tokenResponse;
  try {
    tokenResponse = await fetchImpl(GOOGLE_TOKEN_URL, {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: new URLSearchParams({
        code,
        client_id: env.GOOGLE_CLIENT_ID,
        client_secret: env.GOOGLE_CLIENT_SECRET,
        redirect_uri: REDIRECT_URI,
        grant_type: 'authorization_code',
      }),
    });
  } catch {
    return errorRedirect('google_down');
  }

  if (!tokenResponse.ok) {
    return errorRedirect('google_down');
  }

  let tokens;
  try {
    tokens = await tokenResponse.json();
  } catch {
    return errorRedirect('google_down');
  }
  if (!tokens || typeof tokens.id_token !== 'string' || !tokens.id_token) {
    return errorRedirect('google_down');
  }

  return redirectResponse(
    withTokenInFragment(checked.url.href, tokens.id_token),
    nonceCookie('', 0),
  );
}

async function handleAppleLogin(request, env) {
  const url = new URL(request.url);
  const checked = checkReturnTo(url.searchParams.get('return_to'), env.ALLOWED_ORIGINS);
  if (!checked.url) return errorRedirect('not_allowed', 'apple');

  // Optional: the page may send the SHA-256 (hex) of a random value it keeps.
  // Apple copies it into the token, and Supabase then accepts the token only
  // together with that value, so a token caught on the way is useless.
  const pageNonce = url.searchParams.get('nonce');
  if (pageNonce !== null && !/^[0-9a-f]{64}$/.test(pageNonce)) return errorRedirect('not_allowed', 'apple');

  const nonce = newNonce();
  const state = encodeState({ return_to: checked.url.href, nonce });

  const params = new URLSearchParams({
    client_id: env.APPLE_CLIENT_ID,
    redirect_uri: APPLE_REDIRECT_URI,
    response_type: 'code id_token',
    response_mode: 'form_post',
    scope: 'name email',
    state,
  });
  if (pageNonce) params.set('nonce', pageNonce);

  // URLSearchParams writes spaces as "+"; Apple wants %20.
  const query = params.toString().replace(/\+/g, '%20');
  return redirectResponse(`${APPLE_AUTH_URL}?${query}`, appleCookie(nonce, NONCE_MAX_AGE_S));
}

// Apple sends the person's name once, on their first sign-in, as JSON in the
// "user" field and never in the token.
function appleName(userField) {
  if (typeof userField !== 'string' || !userField) return '';
  try {
    const name = JSON.parse(userField)?.name;
    const parts = [name?.firstName, name?.lastName].filter((part) => typeof part === 'string');
    return parts.join(' ').replace(/[\u0000-\u001f\u007f]/g, '').replace(/\s+/g, ' ').trim().slice(0, NAME_MAX_CHARS);
  } catch {
    return '';
  }
}

async function handleAppleCallback(request, env) {
  const length = Number(request.headers.get('Content-Length') || '0');
  if (length > APPLE_MAX_BODY_BYTES) return errorRedirect('expired', 'apple');

  let form;
  try {
    const body = await request.text();
    if (body.length > APPLE_MAX_BODY_BYTES) return errorRedirect('expired', 'apple');
    form = new URLSearchParams(body);
  } catch {
    return errorRedirect('expired', 'apple');
  }

  // Apple reports a person's own cancel as user_cancelled_authorize; anything
  // else in this field is a failure on Apple's side.
  const appleError = form.get('error');
  if (appleError) {
    const cancelled = appleError === 'user_cancelled_authorize' || appleError === 'access_denied';
    return errorRedirect(cancelled ? 'denied' : 'apple_down', 'apple');
  }

  const idToken = form.get('id_token');
  const stateParam = form.get('state');
  if (!idToken || !stateParam || !/^[\w-]+\.[\w-]+\.[\w-]+$/.test(idToken)) {
    return errorRedirect('expired', 'apple');
  }

  let state;
  try {
    state = decodeState(stateParam);
  } catch {
    return errorRedirect('expired', 'apple');
  }

  const cookieNonce = readCookie(request, APPLE_COOKIE);
  if (!cookieNonce || !constantTimeEqual(cookieNonce, state.nonce)) {
    return errorRedirect('expired', 'apple');
  }

  const checked = checkReturnTo(state.return_to, env.ALLOWED_ORIGINS);
  if (!checked.url) return errorRedirect('not_allowed', 'apple');

  // 303 so the browser follows with a GET and drops the posted form.
  const response = redirectResponse(
    withTokenInFragment(checked.url.href, idToken, 'apple', appleName(form.get('user'))),
    appleCookie('', 0),
  );
  return new Response(null, { status: 303, headers: response.headers });
}

export function createWorker({ fetchImpl = (...args) => fetch(...args) } = {}) {
  return {
    async fetch(request, env) {
      const url = new URL(request.url);

      if (url.pathname === '/google/login' && request.method === 'GET') {
        return handleLogin(request, env);
      }

      if (url.pathname === '/google/callback' && request.method === 'GET') {
        return handleCallback(request, env, fetchImpl);
      }

      if (env.APPLE_CLIENT_ID) {
        if (url.pathname === '/apple/login' && request.method === 'GET') {
          return handleAppleLogin(request, env);
        }
        if (url.pathname === '/apple/callback' && request.method === 'POST') {
          return handleAppleCallback(request, env);
        }
      }

      return errorResponse(404, 'Not found');
    },
  };
}
