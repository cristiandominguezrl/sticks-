// Run with: node --test infrastructure/supabase/functions/delete-account/
import { test } from "node:test";
import assert from "node:assert/strict";
import { forgetSticks, FLEET_FORGET_URL } from "./fleet.ts";

const TOKEN = "aaa.bbb.ccc";

function fake(answers) {
  const calls = [];
  const fetchImpl = async (url, init) => {
    calls.push({ url, init });
    const next = answers.shift();
    if (next instanceof Error) throw next;
    return new Response(next.body, { status: next.status });
  };
  return { calls, fetchImpl };
}

test("sends the person's own token to the fleet server and accepts ok", async () => {
  const { calls, fetchImpl } = fake([{ status: 200, body: '{"ok":true,"sticks":[]}' }]);
  assert.equal(await forgetSticks(TOKEN, FLEET_FORGET_URL, fetchImpl), true);
  assert.equal(calls.length, 1);
  assert.equal(calls[0].url, "https://sticks.party/fleet/forget-me");
  assert.equal(calls[0].init.method, "POST");
  assert.equal(calls[0].init.headers.Authorization, `Bearer ${TOKEN}`);
  assert.equal(calls[0].init.body, "{}");
});

test("tries a second time after a failure", async () => {
  const { calls, fetchImpl } = fake([new Error("down"), { status: 200, body: '{"ok":true}' }]);
  assert.equal(await forgetSticks(TOKEN, FLEET_FORGET_URL, fetchImpl), true);
  assert.equal(calls.length, 2);
});

test("gives up after two failures", async () => {
  const { calls, fetchImpl } = fake([{ status: 503, body: '{"ok":false,"error":"accounts"}' }, new Error("down")]);
  assert.equal(await forgetSticks(TOKEN, FLEET_FORGET_URL, fetchImpl), false);
  assert.equal(calls.length, 2);
});

test("an answer without ok does not count, whatever the status", async () => {
  const { fetchImpl } = fake([{ status: 200, body: '{"ok":false}' }, { status: 200, body: "not json" }]);
  assert.equal(await forgetSticks(TOKEN, FLEET_FORGET_URL, fetchImpl), false);
});

test("a refused token is not retried", async () => {
  const { calls, fetchImpl } = fake([{ status: 401, body: '{"ok":false,"error":"signin"}' }]);
  assert.equal(await forgetSticks(TOKEN, FLEET_FORGET_URL, fetchImpl), false);
  assert.equal(calls.length, 1);
});
