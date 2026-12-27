// Run with: node --test infrastructure/supabase/functions/delete-account/
import { test } from "node:test";
import assert from "node:assert/strict";
import { generateKeyPairSync, verify } from "node:crypto";
import { appleIdsOf, clientSecret, revokeApple } from "./apple.ts";

// A throwaway key made for each run; no real Apple key is in the repository.
const pair = generateKeyPairSync("ec", { namedCurve: "P-256" });
const pem = pair.privateKey.export({ type: "pkcs8", format: "pem" });
const KEY = { teamId: "TEAM123456", keyId: "KEY1234567", privateKey: pem };
const APPLE_USER = [{ provider: "google", id: "g" }, { provider: "apple", id: "row", identity_data: { sub: "001.abc" } }];

const part = (value) => Buffer.from(JSON.stringify(value)).toString("base64url");
const idToken = (sub) => `${part({ alg: "RS256" })}.${part({ sub })}.sig`;

function fake(answers) {
  const calls = [];
  const fetchImpl = async (url, init) => {
    calls.push({ url, body: Object.fromEntries(init.body), method: init.method });
    const next = answers.shift();
    if (next instanceof Error) throw next;
    return new Response(next.body ?? null, { status: next.status });
  };
  return { calls, fetchImpl };
}

test("signs Apple's client secret with the key, valid for five minutes", async () => {
  const secret = await clientSecret(KEY, "party.sticks.app", 1000);
  const [head, claims, signature] = secret.split(".");
  assert.deepEqual(JSON.parse(Buffer.from(head, "base64url")), { alg: "ES256", kid: "KEY1234567" });
  assert.deepEqual(JSON.parse(Buffer.from(claims, "base64url")), {
    iss: "TEAM123456", iat: 1000, exp: 1300, aud: "https://appleid.apple.com", sub: "party.sticks.app",
  });
  assert.ok(verify("sha256", Buffer.from(`${head}.${claims}`),
    { key: pair.publicKey, dsaEncoding: "ieee-p1363" }, Buffer.from(signature, "base64url")));
});

test("accepts a key pasted on one line with written-out line breaks", async () => {
  const secret = await clientSecret({ ...KEY, privateKey: pem.replace(/\n/g, "\\n") }, "party.sticks.app");
  assert.equal(secret.split(".").length, 3);
});

test("trades the code and revokes the refresh token", async () => {
  const { calls, fetchImpl } = fake([
    { status: 200, body: JSON.stringify({ id_token: idToken("001.abc"), refresh_token: "r1", access_token: "a1" }) },
    { status: 200 },
  ]);
  assert.equal(await revokeApple(APPLE_USER, "code1", KEY, fetchImpl), "revoked");
  assert.deepEqual(calls.map((call) => call.url), ["https://appleid.apple.com/auth/token", "https://appleid.apple.com/auth/revoke"]);
  assert.equal(calls[0].body.code, "code1");
  assert.equal(calls[0].body.grant_type, "authorization_code");
  assert.equal(calls[0].body.client_id, "party.sticks.app");
  assert.equal(calls[1].body.token, "r1");
  assert.equal(calls[1].body.token_type_hint, "refresh_token");
  assert.equal(calls[1].body.client_id, "party.sticks.app");
});

test("does nothing for an account without Apple, even with a code", async () => {
  const { calls, fetchImpl } = fake([]);
  assert.equal(await revokeApple([{ provider: "google", id: "g" }], "code1", KEY, fetchImpl), "none");
  assert.equal(await revokeApple(undefined, "code1", KEY, fetchImpl), "none");
  assert.equal(calls.length, 0);
});

test("without a code or without the key, nothing is sent to Apple", async () => {
  const { calls, fetchImpl } = fake([]);
  assert.equal(await revokeApple(APPLE_USER, undefined, KEY, fetchImpl), "not_revoked");
  assert.equal(await revokeApple(APPLE_USER, { a: 1 }, KEY, fetchImpl), "not_revoked");
  assert.equal(await revokeApple(APPLE_USER, "x".repeat(3000), KEY, fetchImpl), "not_revoked");
  assert.equal(await revokeApple(APPLE_USER, "code1", null, fetchImpl), "not_revoked");
  assert.equal(calls.length, 0);
});

test("a code from another Apple account is never revoked", async () => {
  const { calls, fetchImpl } = fake([
    { status: 200, body: JSON.stringify({ id_token: idToken("002.other"), refresh_token: "r1" }) },
  ]);
  assert.equal(await revokeApple(APPLE_USER, "code1", KEY, fetchImpl), "not_revoked");
  assert.equal(calls.length, 1);
});

test("a refusal, a failure or a broken key gives not_revoked and no error", async () => {
  const good = { status: 200, body: JSON.stringify({ id_token: idToken("001.abc"), refresh_token: "r1" }) };
  assert.equal(await revokeApple(APPLE_USER, "c", KEY, fake([{ status: 400, body: '{"error":"invalid_grant"}' }]).fetchImpl), "not_revoked");
  assert.equal(await revokeApple(APPLE_USER, "c", KEY, fake([new Error("down")]).fetchImpl), "not_revoked");
  assert.equal(await revokeApple(APPLE_USER, "c", KEY, fake([{ ...good }, { status: 400, body: "{}" }]).fetchImpl), "not_revoked");
  assert.equal(await revokeApple(APPLE_USER, "c", { ...KEY, privateKey: "nonsense" }, fake([]).fetchImpl), "not_revoked");
});

test("reads the Apple user id from the identity", () => {
  assert.deepEqual(appleIdsOf(APPLE_USER), ["001.abc"]);
  assert.deepEqual(appleIdsOf([{ provider: "apple", id: "001.abc" }]), ["001.abc"]);
  assert.deepEqual(appleIdsOf([]), []);
});
