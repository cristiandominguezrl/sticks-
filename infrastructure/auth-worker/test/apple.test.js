// Sign in with Apple through the helper: Apple posts the id_token to the
// callback, and the helper hands it only to an allowed origin, only to the
// browser that started the flow, and only in the URL fragment. Node only, no
// network. All ids and tokens here are fake placeholders.

import assert from "node:assert/strict";
import test from "node:test";

import worker from "../src/index.js";
import { APPLE_COOKIE, ERROR_PAGE } from "../src/app.js";

const AUTH = "https://auth.sticks.party";
const ID_TOKEN = "eyJhbGciOiJSUzI1NiJ9.eyJzdWIiOiJ1bml0In0.c2lnbmF0dXJl";
const RETURN_TO = "https://sticks.party/auth/callback/?redirect_to=%2Flink%2F";
const HASHED = "a".repeat(64);

const env = (overrides = {}) => ({
  ALLOWED_ORIGINS: "https://sticks.party,https://www.sticks.party,http://localhost:8788",
  GOOGLE_CLIENT_ID: "unit-client-id.apps.googleusercontent.com",
  GOOGLE_CLIENT_SECRET: "unit-client-secret",
  APPLE_CLIENT_ID: "party.sticks.unit",
  ...overrides,
});

const login = (query, e = env()) => worker.fetch(new Request(`${AUTH}/apple/login?${query}`), e);

function post(fields, cookie, e = env()) {
  const headers = { "Content-Type": "application/x-www-form-urlencoded" };
  if (cookie) headers.Cookie = cookie;
  return worker.fetch(
    new Request(`${AUTH}/apple/callback`, { method: "POST", headers, body: new URLSearchParams(fields) }),
    e,
  );
}

async function start(extra = "") {
  const response = await login(`return_to=${encodeURIComponent(RETURN_TO)}${extra}`);
  assert.equal(response.status, 302);
  const apple = new URL(response.headers.get("location"));
  const setCookie = response.headers.get("set-cookie");
  return { apple, setCookie, cookie: setCookie.split(";")[0], state: apple.searchParams.get("state") };
}

const assertError = (response, code) => {
  assert.ok([302, 303].includes(response.status));
  assert.equal(response.headers.get("location"), `${ERROR_PAGE}#error=${code}&provider=apple`);
};

test("login sends the browser to Apple with form_post and a cross-site cookie", async () => {
  const { apple, setCookie } = await start();
  assert.equal(apple.origin + apple.pathname, "https://appleid.apple.com/auth/authorize");
  assert.equal(apple.searchParams.get("client_id"), "party.sticks.unit");
  assert.equal(apple.searchParams.get("redirect_uri"), "https://auth.sticks.party/apple/callback");
  assert.equal(apple.searchParams.get("response_type"), "code id_token");
  assert.equal(apple.searchParams.get("response_mode"), "form_post");
  assert.equal(apple.searchParams.get("scope"), "name email");
  assert.equal(apple.searchParams.get("nonce"), null);
  assert.ok(!apple.search.includes("+"), "spaces go to Apple as %20");
  assert.match(setCookie, new RegExp(`^${APPLE_COOKIE}=[\\w-]{40,}; Path=/; Secure; HttpOnly; SameSite=None; Max-Age=600$`));
});

test("login passes on the page's hashed nonce and refuses a malformed one", async () => {
  const { apple } = await start(`&nonce=${HASHED}`);
  assert.equal(apple.searchParams.get("nonce"), HASHED);
  assertError(await login(`return_to=${encodeURIComponent(RETURN_TO)}&nonce=abc`), "not_allowed");
});

test("login refuses a return address that is not ours", async () => {
  assertError(await login(`return_to=${encodeURIComponent("https://evil.example/")}`), "not_allowed");
  assertError(await login(""), "not_allowed");
});

test("callback hands the token to the return address in the fragment", async () => {
  const { state, cookie } = await start();
  const response = await post({ id_token: ID_TOKEN, code: "c", state }, cookie);
  assert.equal(response.status, 303);
  const target = new URL(response.headers.get("location"));
  assert.equal(target.origin + target.pathname + target.search, RETURN_TO);
  assert.equal(target.hash, `#id_token=${ID_TOKEN}&provider=apple`);
  assert.match(response.headers.get("set-cookie"), new RegExp(`^${APPLE_COOKIE}=; .*Max-Age=0$`));
  assert.equal(response.headers.get("referrer-policy"), "no-referrer");
  assert.equal(response.headers.get("cache-control"), "no-store");
});

test("callback passes on the name Apple sends on the first sign-in, cleaned and capped", async () => {
  const { state, cookie } = await start();
  const user = JSON.stringify({ name: { firstName: " Robin\n", lastName: "O'Stick " + "x".repeat(80) }, email: "hidden@privaterelay.appleid.com" });
  const response = await post({ id_token: ID_TOKEN, state, user }, cookie);
  const params = new URLSearchParams(new URL(response.headers.get("location")).hash.slice(1));
  assert.equal(params.get("provider"), "apple");
  assert.equal(params.get("name").length, 60);
  assert.ok(params.get("name").startsWith("Robin O'Stick x"));
  assert.ok(!response.headers.get("location").includes("privaterelay"));
});

test("callback ignores a user field that is not the expected JSON", async () => {
  const { state, cookie } = await start();
  const response = await post({ id_token: ID_TOKEN, state, user: "{not json" }, cookie);
  assert.equal(new URL(response.headers.get("location")).hash, `#id_token=${ID_TOKEN}&provider=apple`);
});

test("callback refuses another browser: no cookie, wrong cookie, Google's cookie", async () => {
  const { state, cookie } = await start();
  assertError(await post({ id_token: ID_TOKEN, state }), "expired");
  assertError(await post({ id_token: ID_TOKEN, state }, `${APPLE_COOKIE}=${"x".repeat(43)}`), "expired");
  assertError(await post({ id_token: ID_TOKEN, state }, cookie.replace(APPLE_COOKIE, "__Host-sticks_oauth")), "expired");
});

test("callback refuses a state that points somewhere else", async () => {
  const { cookie } = await start();
  const nonce = cookie.split("=")[1];
  const state = Buffer.from(JSON.stringify({ return_to: "https://evil.example/", nonce }), "utf8").toString("base64url");
  const response = await post({ id_token: ID_TOKEN, state }, cookie);
  assertError(response, "not_allowed");
  assert.ok(!response.headers.get("location").includes(ID_TOKEN));
});

test("callback maps a cancelled sign-in, a missing token and junk to the error page", async () => {
  const { state, cookie } = await start();
  assertError(await post({ error: "user_cancelled_authorize", state }, cookie), "denied");
  assertError(await post({ error: "server_error", state }, cookie), "apple_down");
  assertError(await post({ state }, cookie), "expired");
  assertError(await post({ id_token: "not a token", state }, cookie), "expired");
  assertError(await post({ id_token: ID_TOKEN, state: "%%%" }, cookie), "expired");
});

test("callback refuses an oversized form", async () => {
  const { state, cookie } = await start();
  assertError(await post({ id_token: ID_TOKEN, state, user: "x".repeat(20000) }, cookie), "expired");
});

test("Apple routes do not exist until the Services ID is set, and GET on the callback never does", async () => {
  const off = env({ APPLE_CLIENT_ID: undefined });
  assert.equal((await login(`return_to=${encodeURIComponent(RETURN_TO)}`, off)).status, 404);
  assert.equal((await post({ id_token: ID_TOKEN, state: "x" }, null, off)).status, 404);
  assert.equal((await worker.fetch(new Request(`${AUTH}/apple/callback?id_token=${ID_TOKEN}`), env())).status, 404);
});
