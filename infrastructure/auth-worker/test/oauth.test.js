// the Google sign-in helper hands the id_token only to an exact
// allowed origin, only to the browser that started the flow, and only in the
// URL fragment. Node only, no network: the Google token exchange is a fake
// fetch. All ids and secrets here are obviously fake placeholders.

import assert from "node:assert/strict";
import test from "node:test";

import worker from "../src/index.js";
import { ERROR_PAGE, NONCE_COOKIE, checkReturnTo, createWorker } from "../src/app.js";

const AUTH = "https://auth.sticks.party";
const ALLOWED = "https://sticks.party,https://www.sticks.party,http://localhost:8788";
const ID_TOKEN = "eyJhbGciOiJSUzI1NiJ9.eyJzdWIiOiJ1bml0In0.c2lnbmF0dXJl";
const CALLBACK = "https://sticks.party/auth/callback/?redirect_to=%2Freport%2F%3Fid%3Dabc%26x%3D1";

const env = (overrides = {}) => ({
  ALLOWED_ORIGINS: ALLOWED,
  GOOGLE_CLIENT_ID: "unit-client-id.apps.googleusercontent.com",
  GOOGLE_CLIENT_SECRET: "unit-client-secret",
  ...overrides,
});

function fakeGoogle(reply = () => new Response(JSON.stringify({ id_token: ID_TOKEN }), {
  status: 200,
  headers: { "Content-Type": "application/json" },
})) {
  const calls = [];
  const fetchImpl = async (url, init) => {
    calls.push({ url: String(url), init });
    return reply(url, init);
  };
  return { calls, worker: createWorker({ fetchImpl }) };
}

const loginRequest = (returnTo) =>
  new Request(`${AUTH}/google/login?return_to=${encodeURIComponent(returnTo)}`);

function encodeState(obj) {
  return Buffer.from(JSON.stringify(obj), "utf8").toString("base64url");
}

function decodeState(param) {
  return JSON.parse(Buffer.from(param, "base64url").toString("utf8"));
}

function callbackRequest({ state, cookie, code = "unit-auth-code" }) {
  const params = new URLSearchParams();
  if (code) params.set("code", code);
  if (state) params.set("state", state);
  const headers = cookie ? { Cookie: cookie } : {};
  return new Request(`${AUTH}/google/callback?${params}`, { headers });
}

// Runs a real login and returns what the browser would carry to the callback.
async function startLogin(returnTo = CALLBACK) {
  const response = await worker.fetch(loginRequest(returnTo), env());
  assert.equal(response.status, 302);
  const google = new URL(response.headers.get("location"));
  const setCookie = response.headers.get("set-cookie");
  const nonce = setCookie.split(";")[0].split("=")[1];
  return { state: google.searchParams.get("state"), nonce, cookie: `${NONCE_COOKIE}=${nonce}` };
}

// Every failure sends the browser to the site's fixed error address with a
// short code, never to the address the request asked for, and never a token.
function assertError(response, code, label) {
  assert.equal(response.status, 302, label);
  assert.equal(response.headers.get("location"), `${ERROR_PAGE}#error=${code}&provider=google`, label);
  assert.equal(response.headers.get("set-cookie"), null, label);
}

function assertNoToken(response) {
  const location = response.headers.get("location") || "";
  assert.ok(location.startsWith(`${ERROR_PAGE}#error=`), location);
  assert.ok(!location.includes("id_token"), location);
}

test("an exact allowed origin starts the Google flow with a bound state cookie", async () => {
  for (const returnTo of [
    CALLBACK,
    "https://www.sticks.party/auth/callback/",
    "http://localhost:8788/auth/callback/",
  ]) {
    const response = await worker.fetch(loginRequest(returnTo), env());
    assert.equal(response.status, 302, returnTo);

    const google = new URL(response.headers.get("location"));
    assert.equal(google.origin + google.pathname, "https://accounts.google.com/o/oauth2/v2/auth");
    assert.equal(google.searchParams.get("redirect_uri"), "https://auth.sticks.party/google/callback");
    assert.equal(google.searchParams.get("response_type"), "code");
    assert.equal(google.searchParams.get("client_id"), env().GOOGLE_CLIENT_ID);
    assert.equal(google.searchParams.get("nonce"), null, "no OIDC nonce: Supabase would then require it");

    const setCookie = response.headers.get("set-cookie");
    assert.match(
      setCookie,
      /^__Host-sticks_oauth=[A-Za-z0-9_-]{43}; Path=\/; Secure; HttpOnly; SameSite=Lax; Max-Age=600$/,
    );
    const nonce = setCookie.split(";")[0].split("=")[1];

    const state = decodeState(google.searchParams.get("state"));
    assert.deepEqual(Object.keys(state).sort(), ["nonce", "return_to"]);
    assert.equal(state.nonce, nonce);
    // Path and query survive exactly, decoded once (no double decoding).
    assert.equal(state.return_to, new URL(returnTo).href);
    assert.equal(response.headers.get("cache-control"), "no-store");
  }
});

test("every login gets a fresh nonce", async () => {
  const a = await startLogin();
  const b = await startLogin();
  assert.notEqual(a.nonce, b.nonce);
});

test("look-alike and foreign origins are refused with no cookie", async () => {
  for (const returnTo of [
    "https://sticks.party.example.invalid/",
    "https://sticks.party.attacker.tld/auth/callback/",
    "https://evilsticks.party/",
    "https://sticks.party:8443/auth/callback/",
    "https://auth.sticks.party/google/callback",
    "http://localhost:8789/auth/callback/",
    "https://example.com/?https://sticks.party/",
  ]) {
    const response = await worker.fetch(loginRequest(returnTo), env());
    assertError(response, "not_allowed", returnTo);
  }
});

test("a missing or malformed return_to is refused", async () => {
  const missing = await worker.fetch(new Request(`${AUTH}/google/login`), env());
  assertError(missing, "not_allowed", "missing");

  for (const returnTo of [
    "not a url",
    "/auth/callback/",
    "//sticks.party/auth/callback/",
    "javascript:alert(1)",
    "data:text/html,hi",
    "ftp://sticks.party/",
    "http://example.com/",
    "http://sticks.party/auth/callback/",
    "https://user:pass@sticks.party/auth/callback/",
  ]) {
    const response = await worker.fetch(loginRequest(returnTo), env());
    assertError(response, "not_allowed", returnTo);
  }
});

test("checkReturnTo compares whole origins, never prefixes", () => {
  assert.ok(checkReturnTo("https://sticks.party/x", ALLOWED).url);
  assert.equal(checkReturnTo("https://sticks.party.evil.tld/x", ALLOWED).status, 403);
  assert.equal(checkReturnTo("https://sticks.party/x", "").status, 403);
  assert.equal(checkReturnTo("https://sticks.party/x", " https://sticks.party ").url.origin, "https://sticks.party");
});

test("the callback without the state cookie is refused and never redeems the code", async () => {
  const { state } = await startLogin();
  const google = fakeGoogle();
  const response = await google.worker.fetch(callbackRequest({ state }), env());
  assertError(response, "expired");
  assert.equal(google.calls.length, 0);
});

test("the callback with a cookie from another flow is refused", async () => {
  const victim = await startLogin();
  const attacker = await startLogin();
  const google = fakeGoogle();

  // Login CSRF: the attacker's state (and code) planted into a browser that
  // holds its own, different nonce.
  for (const cookie of [
    victim.cookie,
    `${NONCE_COOKIE}=`,
    `${NONCE_COOKIE}=${attacker.nonce}x`,
    `other=${attacker.nonce}`,
  ]) {
    const response = await google.worker.fetch(callbackRequest({ state: attacker.state, cookie }), env());
    assertError(response, "expired", cookie);
  }
  assert.equal(google.calls.length, 0);
});

test("a state without a nonce (the old format) is refused", async () => {
  // Old states are standard base64, which may hold + or /: those are 400,
  // the rest decode and fail the nonce check with 403. Neither redirects.
  const old = Buffer.from(JSON.stringify({ return_to: CALLBACK })).toString("base64");
  const google = fakeGoogle();
  const response = await google.worker.fetch(
    callbackRequest({ state: old.replace(/=+$/, ""), cookie: `${NONCE_COOKIE}=anything` }),
    env(),
  );
  assertError(response, "expired");
  assert.equal(google.calls.length, 0);
});

test("the happy path delivers the token in the fragment and clears the cookie", async () => {
  const { state, cookie } = await startLogin();
  const google = fakeGoogle();
  const response = await google.worker.fetch(
    callbackRequest({ state, cookie: `theme=light; ${cookie}; other=1` }),
    env(),
  );

  assert.equal(response.status, 302);
  const location = response.headers.get("location");
  assert.equal(
    location,
    `${CALLBACK}#id_token=${encodeURIComponent(ID_TOKEN)}&provider=google`,
  );
  const landed = new URL(location);
  assert.equal(landed.searchParams.get("id_token"), null, "the token never rides in the query");
  assert.equal(landed.searchParams.get("redirect_to"), "/report/?id=abc&x=1");
  assert.equal(
    response.headers.get("set-cookie"),
    "__Host-sticks_oauth=; Path=/; Secure; HttpOnly; SameSite=Lax; Max-Age=0",
  );
  assert.equal(response.headers.get("cache-control"), "no-store");
  assert.equal(response.headers.get("referrer-policy"), "no-referrer");

  assert.equal(google.calls.length, 1);
  assert.equal(google.calls[0].url, "https://oauth2.googleapis.com/token");
  const body = new URLSearchParams(String(google.calls[0].init.body));
  assert.equal(body.get("code"), "unit-auth-code");
  assert.equal(body.get("grant_type"), "authorization_code");
  assert.equal(body.get("redirect_uri"), "https://auth.sticks.party/google/callback");
});

test("an existing fragment on return_to is kept and the token appended", async () => {
  const { state, cookie } = await startLogin("https://sticks.party/auth/callback/#from=menu");
  const response = await fakeGoogle().worker.fetch(callbackRequest({ state, cookie }), env());
  assert.equal(response.status, 302);
  assert.equal(
    response.headers.get("location"),
    `https://sticks.party/auth/callback/#from=menu&id_token=${encodeURIComponent(ID_TOKEN)}&provider=google`,
  );
});

test("a tampered state origin is refused even with a matching nonce", async () => {
  const { nonce, cookie } = await startLogin();
  const google = fakeGoogle();
  for (const returnTo of [
    "https://sticks.party.attacker.tld/",
    "https://attacker.tld/",
    "not a url",
    "",
  ]) {
    const state = encodeState({ return_to: returnTo, nonce });
    const response = await google.worker.fetch(callbackRequest({ state, cookie }), env());
    assertError(response, "not_allowed", returnTo);
  }
  assert.equal(google.calls.length, 0);
});

test("a malformed state, missing code or Google error goes to the error page", async () => {
  const { state, cookie } = await startLogin();
  const google = fakeGoogle();
  const cases = [
    [callbackRequest({ state: "%%%not-base64", cookie }), "expired"],
    [callbackRequest({ state: encodeState(["array"]).slice(0, 5), cookie }), "expired"],
    [callbackRequest({ state, cookie, code: "" }), "expired"],
    [new Request(`${AUTH}/google/callback?error=access_denied&state=${state}`, { headers: { Cookie: cookie } }), "denied"],
  ];
  for (const [request, code] of cases) {
    const response = await google.worker.fetch(request, env());
    assertError(response, code, request.url);
    assertNoToken(response);
  }
  assert.equal(google.calls.length, 0);
});

test("a failed token exchange goes to the error page", async () => {
  const replies = [
    () => new Response("nope", { status: 400 }),
    () => new Response("not json", { status: 200 }),
    () => new Response(JSON.stringify({ access_token: "x" }), { status: 200 }),
    () => { throw new Error("network down"); },
  ];
  for (const reply of replies) {
    const { state, cookie } = await startLogin();
    const response = await fakeGoogle(reply).worker.fetch(callbackRequest({ state, cookie }), env());
    assertError(response, "google_down");
    assertNoToken(response);
  }
});

test("other paths and methods are 404", async () => {
  for (const request of [
    new Request(`${AUTH}/`),
    new Request(`${AUTH}/google/login`, { method: "POST" }),
    new Request(`${AUTH}/google/callback`, { method: "POST" }),
  ]) {
    const response = await worker.fetch(request, env());
    assert.equal(response.status, 404);
  }
});
