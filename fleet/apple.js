// How often the app was downloaded, from Apple's daily sales reports. A day's report comes the next
// morning (Pacific) and stays for a year; what it says is kept in app_days, so each day is asked for once.
// Needs, set on the worker: APPLE_KEY (the .p8 of a team key with the role Sales and Reports, which can
// read these reports and change nothing), APPLE_KEY_ID, APPLE_ISSUER and APPLE_VENDOR.

const APP = '6851363504', NEW = new Set(['1', '1F', '1T']);        // Apple's codes for an app got for the first time
const SETTLED = 4, AT_ONCE = 14;                                     // days until "no report" means none; reports asked for in one go
const b64 = (bytes) => btoa(String.fromCharCode(...new Uint8Array(bytes))).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
const text = (o) => b64(new TextEncoder().encode(JSON.stringify(o)));
const back = (day, n) => new Date(Date.parse(`${day}T12:00:00Z`) - n * 86400e3).toISOString().slice(0, 10);

async function pass(env, now) {
  const der = Uint8Array.from(atob(env.APPLE_KEY.replace(/-----[^-]+-----/g, '').replace(/\s+/g, '')), (c) => c.charCodeAt(0));
  const key = await crypto.subtle.importKey('pkcs8', der, { name: 'ECDSA', namedCurve: 'P-256' }, false, ['sign']);
  const head = `${text({ alg: 'ES256', kid: env.APPLE_KEY_ID.trim(), typ: 'JWT' })}.${text({ iss: env.APPLE_ISSUER.trim(), iat: now - 30, exp: now + 600, aud: 'appstoreconnect-v1' })}`;
  return `${head}.${b64(await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, key, new TextEncoder().encode(head)))}`;
}

// The report is a table with tabs; its columns are found by name.
export function count(report) {
  const [head, ...rows] = report.trim().split(/\r?\n/).map((line) => line.split('\t').map((x) => x.trim()));
  const [app, type, units] = ['Apple Identifier', 'Product Type Identifier', 'Units'].map((name) => head.indexOf(name));
  if (app < 0 || type < 0 || units < 0) throw new Error('unknown report');
  return rows.reduce((n, r) => n + (r[app] === APP && NEW.has(r[type]) ? Number(r[units]) || 0 : 0), 0);
}

async function report(env, day, token, fetcher) {
  const q = new URLSearchParams({ 'filter[frequency]': 'DAILY', 'filter[reportType]': 'SALES', 'filter[reportSubType]': 'SUMMARY', 'filter[vendorNumber]': env.APPLE_VENDOR.trim(), 'filter[reportDate]': day });
  const r = await fetcher(`https://api.appstoreconnect.apple.com/v1/salesReports?${q}`, { headers: { authorization: `Bearer ${token}`, accept: 'application/a-gzip, application/json' }, signal: AbortSignal.timeout(8000) });
  if (r.status === 404) return null;                                 // no report: not ready yet, or nothing that day
  if (!r.ok) throw new Error(`${r.status} ${(await r.text()).slice(0, 300)}`);
  return count(await new Response(r.body.pipeThrough(new DecompressionStream('gzip'))).text());
}

export async function downloads(env, today, first, fetcher) {
  if (!env.APPLE_KEY || !env.APPLE_KEY_ID || !env.APPLE_ISSUER || !env.APPLE_VENDOR) return { state: 'off' };
  let failed = false;
  try {
    const kept = new Set((await env.DB.prepare('SELECT day FROM app_days').all()).results.map((r) => r.day));
    const since = [env.APPLE_SINCE || '', back(today, 360)].sort()[1], missing = [];
    for (let i = 1; missing.length < AT_ONCE && back(today, i) >= since; i++) if (!kept.has(back(today, i))) missing.push(back(today, i));
    if (missing.length) {
      const token = await pass(env, Math.floor(Date.now() / 1000));
      await Promise.all(missing.map(async (day) => {
        try {
          let n = await report(env, day, token, fetcher);
          if (n === null && day <= back(today, SETTLED)) n = 0;
          if (n !== null) await env.DB.prepare('INSERT INTO app_days (day, n) VALUES (?, ?) ON CONFLICT (day) DO UPDATE SET n = excluded.n').bind(day, n).run();
        } catch (e) { failed = true; console.error('launch: downloads', day, e && e.message); }
      }));
    }
    const days = (await env.DB.prepare('SELECT day, n FROM app_days ORDER BY day').all()).results;
    if (!days.length) return { state: failed ? 'failed' : 'on', days, all: 0, through: null };
    return { state: 'on', days: days.filter((r) => r.day >= first), all: days.reduce((t, r) => t + r.n, 0), through: days.at(-1).day };
  } catch (e) {
    console.error('launch: downloads', e && e.message);
    return { state: 'failed' };
  }
}
