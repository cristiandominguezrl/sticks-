// Runs Code.gs in Node with small stand-ins for Google's services.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import vm from "node:vm";

const SOURCE = readFileSync(new URL("../Code.gs", import.meta.url), "utf8");

// A sheet as rows of cells, 1-based like Apps Script.
function fakeSheet(rows) {
  const grid = rows.map((r) => r.slice());
  const cellAt = (row, col) => ({
    getValue: () => (grid[row - 1] && grid[row - 1][col - 1] !== undefined ? grid[row - 1][col - 1] : ""),
    setValue: (v) => { while (grid.length < row) grid.push([]); grid[row - 1][col - 1] = v; },
    clearContent: () => { grid[row - 1][col - 1] = ""; },
    getValues: () => [[cellAt(row, col).getValue()]],
  });
  return {
    grid,
    getLastRow: () => grid.length,
    deleteRow: (row) => { grid.splice(row - 1, 1); },
    appendRow: (r) => grid.push(r.map((v) => (typeof v === "string" && v.startsWith("'") ? v.slice(1) : v))),
    getRange: (row, col, n = 1) =>
      n === 1 ? cellAt(row, col)
        : { getValues: () => Array.from({ length: n }, (_, i) => [cellAt(row + i, col).getValue()]) },
  };
}

function load({ rows = [["time", "email", "page"]], supabase } = {}) {
  const sheet = fakeSheet(rows);
  const fetches = [];
  const logs = [];
  const sandbox = {
    SpreadsheetApp: { openById: () => ({ getSheets: () => [sheet] }) },
    LockService: { getScriptLock: () => ({ waitLock() {}, releaseLock() {} }) },
    ContentService: {
      MimeType: { JSON: "json" },
      createTextOutput: (text) => ({ text, setMimeType() { return this; } }),
    },
    UrlFetchApp: {
      fetch: (url, options) => {
        fetches.push({ url, options });
        const reply = supabase ? supabase(options) : { code: 401, body: "{}" };
        if (reply.throws) throw new Error("network");
        return { getResponseCode: () => reply.code, getContentText: () => reply.body };
      },
    },
    console: { log: (...a) => logs.push(a.join(" ")) },
    Logger: { log: (...a) => logs.push(a.join(" ")) },
  };
  vm.runInNewContext(SOURCE, sandbox);
  const post = (parameter) => JSON.parse(sandbox.doPost({ parameter }).text);
  return { sheet, fetches, logs, post, sandbox };
}

const TOKEN = "aaa.bbb.ccc";
const dana = (options) =>
  options.headers.Authorization === `Bearer ${TOKEN}`
    ? { code: 200, body: JSON.stringify({ email: "Dana@Example.com", email_confirmed_at: "2026-01-01T00:00:00Z" }) }
    : { code: 401, body: "{}" };
const emails = (sheet) => sheet.grid.slice(1).map((r) => [r[1], r[3] ? "off" : "on"]);

test("the footer form still adds an address once, without sign-in", () => {
  const s = load();
  assert.deepEqual(s.post({ email: " New@Example.com ", page: "sticks.party/", website: "" }), { ok: true });
  assert.deepEqual(s.post({ email: "new@example.com", page: "sticks.party/build/" }), { ok: true });
  assert.deepEqual(emails(s.sheet), [["new@example.com", "on"]]);
  assert.equal(s.sheet.grid[1][2], "sticks.party/");
  assert.equal(s.fetches.length, 0);
});

test("the footer form keeps its trap field and its email check", () => {
  const s = load();
  assert.deepEqual(s.post({ email: "bot@example.com", website: "x" }), { ok: true });
  assert.deepEqual(s.post({ email: "nope" }), { ok: false, error: "email" });
  assert.deepEqual(s.post({}), { ok: false, error: "email" });
  assert.equal(s.sheet.grid.length, 1);
});

test("switching on in an account adds the token's own address once", () => {
  const s = load({ supabase: dana });
  const body = { action: "account", subscribed: "true", token: TOKEN, email: "victim@example.com" };
  assert.deepEqual(s.post(body), { ok: true, subscribed: true });
  assert.deepEqual(s.post(body), { ok: true, subscribed: true });
  assert.deepEqual(emails(s.sheet), [["dana@example.com", "on"]]);
  assert.equal(s.fetches[0].url, "https://sfsahxcezvvalmolhmgi.supabase.co/auth/v1/user");
});

test("switching off marks the same row, also one from the form, and leaves others alone", () => {
  const rows = [["time", "email", "page"], ["t1", "other@example.com", "p"], ["t2", "dana@example.com", "sticks.party/"]];
  const s = load({ rows, supabase: dana });
  assert.deepEqual(s.post({ action: "account", subscribed: "false", token: TOKEN }), { ok: true, subscribed: false });
  assert.deepEqual(emails(s.sheet), [["other@example.com", "on"], ["dana@example.com", "off"]]);
  assert.deepEqual(s.sheet.grid[1], ["t1", "other@example.com", "p"]);
  assert.deepEqual(s.sheet.grid[2].slice(0, 3), ["t2", "dana@example.com", "sticks.party/"]);
  assert.equal(s.sheet.grid[0][3], "unsubscribed");
  assert.equal(s.sheet.grid.length, 3);
});

test("switching off when not on the list adds nothing", () => {
  const s = load({ supabase: dana });
  assert.deepEqual(s.post({ action: "account", subscribed: "false", token: TOKEN }), { ok: true, subscribed: false });
  assert.equal(s.sheet.grid.length, 1);
});

test("someone who unsubscribed is subscribed again by the switch or by the form", () => {
  const rows = [["time", "email", "page", "unsubscribed"], ["t", "dana@example.com", "p", "2026-12-01"]];
  const viaSwitch = load({ rows, supabase: dana });
  viaSwitch.post({ action: "account", subscribed: "true", token: TOKEN });
  assert.deepEqual(emails(viaSwitch.sheet), [["dana@example.com", "on"]]);
  const viaForm = load({ rows });
  assert.deepEqual(viaForm.post({ email: "dana@example.com", page: "x" }), { ok: true });
  assert.deepEqual(emails(viaForm.sheet), [["dana@example.com", "on"]]);
  assert.equal(viaForm.sheet.grid.length, 2);
});

test("a missing, malformed or refused token never touches the sheet", () => {
  const unconfirmed = () => ({ code: 200, body: JSON.stringify({ email: "dana@example.com", email_confirmed_at: null }) });
  const cases = [
    [{ action: "account", subscribed: "true" }, dana, "auth", 0],
    [{ action: "account", subscribed: "true", token: "not a token" }, dana, "auth", 0],
    [{ action: "account", subscribed: "true", token: "x.y.z" }, dana, "auth", 1],
    [{ action: "account", subscribed: "true", token: TOKEN }, unconfirmed, "auth", 1],
    [{ action: "account", subscribed: "maybe", token: TOKEN }, dana, "bad", 0],
    [{ action: "account", subscribed: "true", token: TOKEN }, () => ({ code: 500, body: "" }), "upstream", 1],
    [{ action: "account", subscribed: "true", token: TOKEN }, () => ({ code: 200, body: "<html>" }), "upstream", 1],
    [{ action: "account", subscribed: "true", token: TOKEN }, () => ({ throws: true }), "upstream", 1],
  ];
  for (const [body, supabase, error, fetchCount] of cases) {
    const s = load({ supabase });
    assert.deepEqual(s.post(body), { ok: false, error }, JSON.stringify(body));
    assert.equal(s.fetches.length, fetchCount, JSON.stringify(body));
    assert.equal(s.sheet.grid.length, 1);
  }
});

test("the token is never logged or written to the sheet", () => {
  const s = load({ supabase: dana });
  s.post({ action: "account", subscribed: "true", token: TOKEN });
  s.post({ action: "account", subscribed: "false", token: TOKEN });
  assert.equal(s.logs.length, 0);
  assert.equal(JSON.stringify(s.sheet.grid).includes(TOKEN), false);
  assert.equal(/console\.|Logger\./.test(SOURCE), false);
});

test("deleting an account removes only that person's own row", () => {
  const rows = [["time", "email", "page"], ["t1", "other@example.com", "p"], ["t2", "dana@example.com", "p"], ["t3", "last@example.com", "p"]];
  const s = load({ rows, supabase: dana });
  assert.deepEqual(s.post({ action: "remove", token: TOKEN, email: "other@example.com" }), { ok: true, removed: true });
  assert.deepEqual(emails(s.sheet), [["other@example.com", "on"], ["last@example.com", "on"]]);
  assert.deepEqual(s.post({ action: "remove", token: TOKEN }), { ok: true, removed: false });
  assert.equal(s.sheet.grid.length, 3);
});

test("remove without a valid token deletes nothing", () => {
  const rows = [["time", "email", "page"], ["t2", "dana@example.com", "p"]];
  for (const body of [{ action: "remove" }, { action: "remove", token: "junk" }, { action: "remove", token: "x.y.z" }, { action: "remove", email: "dana@example.com" }]) {
    const s = load({ rows, supabase: dana });
    assert.deepEqual(s.post(body), { ok: false, error: "auth" });
    assert.equal(s.sheet.grid.length, 2);
  }
});
