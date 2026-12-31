// A made-up fleet, to judge the page at size: 1,000 sticks from 700 owners over a year. Nothing here
// is real or is sent anywhere; the page says "Made-up sticks" for as long as this is what it shows.
// It answers the same questions the server does (worker.js), in the same shapes, from one model:
// every stick has habits, its habits give its evenings, and every number is added up from those.

const HOUR = 3600, DAY = 86400, STEP = 1800, YEAR = 400;

// a number from 0 to 1 that is always the same for the same three inputs
function rnd(a, b, c) {
  let h = Math.imul(a ^ 0x9e3779b9, 0x85ebca6b) ^ Math.imul(b + 0x7f4a7c15, 0xc2b2ae35) ^ Math.imul(c + 0x165667b1, 0x27d4eb2f);
  h = Math.imul(h ^ (h >>> 15), 0x2c1b3c6d); h = Math.imul(h ^ (h >>> 12), 0x297a2d39);
  return ((h ^ (h >>> 15)) >>> 0) / 4294967296;
}
const bell = (a, b) => (rnd(a, b, 1) + rnd(a, b, 2) + rnd(a, b, 3) + rnd(a, b, 4) - 2) / 0.58;   // about -3 to 3, mostly near 0

// [town, region, country, hours east of Greenwich, lat, lon, how common]
const TOWNS = [
  ['San Francisco', 'California', 'US', -8, 37.8, -122.4, 90], ['Oakland', 'California', 'US', -8, 37.8, -122.3, 70], ['Berkeley', 'California', 'US', -8, 37.9, -122.3, 34],
  ['Los Angeles', 'California', 'US', -8, 34.1, -118.2, 76], ['San Diego', 'California', 'US', -8, 32.7, -117.2, 26], ['Santa Cruz', 'California', 'US', -8, 37, -122, 18],
  ['Sacramento', 'California', 'US', -8, 38.6, -121.5, 16], ['Reno', 'Nevada', 'US', -8, 39.5, -119.8, 30], ['Portland', 'Oregon', 'US', -8, 45.5, -122.7, 40],
  ['Seattle', 'Washington', 'US', -8, 47.6, -122.3, 44], ['Denver', 'Colorado', 'US', -7, 39.7, -105, 30], ['Salt Lake City', 'Utah', 'US', -7, 40.8, -111.9, 12],
  ['Austin', 'Texas', 'US', -6, 30.3, -97.7, 32], ['Chicago', 'Illinois', 'US', -6, 41.9, -87.6, 24], ['New Orleans', 'Louisiana', 'US', -6, 30, -90.1, 10],
  ['New York', 'New York', 'US', -5, 40.7, -74, 58], ['Boston', 'Massachusetts', 'US', -5, 42.4, -71.1, 18], ['Miami', 'Florida', 'US', -5, 25.8, -80.2, 16],
  ['Asheville', 'North Carolina', 'US', -5, 35.6, -82.6, 8], ['Vancouver', 'British Columbia', 'CA', -8, 49.3, -123.1, 22], ['Toronto', 'Ontario', 'CA', -5, 43.7, -79.4, 16],
  ['Montreal', 'Quebec', 'CA', -5, 45.5, -73.6, 10], ['Mexico City', 'CDMX', 'MX', -6, 19.4, -99.1, 10], ['London', 'England', 'GB', 0, 51.5, -0.1, 34],
  ['Bristol', 'England', 'GB', 0, 51.5, -2.6, 8], ['Berlin', 'Berlin', 'DE', 1, 52.5, 13.4, 30], ['Amsterdam', 'North Holland', 'NL', 1, 52.4, 4.9, 20],
  ['Barcelona', 'Catalonia', 'ES', 1, 41.4, 2.2, 16], ['Madrid', 'Madrid', 'ES', 1, 40.4, -3.7, 10], ['Paris', 'Ile-de-France', 'FR', 1, 48.9, 2.4, 14],
  ['Lisbon', 'Lisbon', 'PT', 0, 38.7, -9.1, 10], ['Copenhagen', 'Capital Region', 'DK', 1, 55.7, 12.6, 8], ['Tel Aviv', 'Tel Aviv', 'IL', 2, 32.1, 34.8, 12],
  ['Cape Town', 'Western Cape', 'ZA', 2, -33.9, 18.4, 8], ['Sydney', 'New South Wales', 'AU', 11, -33.9, 151.2, 16], ['Melbourne', 'Victoria', 'AU', 11, -37.8, 145, 14],
  ['Auckland', 'Auckland', 'NZ', 13, -36.8, 174.8, 6], ['Tokyo', 'Tokyo', 'JP', 9, 35.7, 139.7, 8], ['Sao Paulo', 'Sao Paulo', 'BR', -3, -23.6, -46.6, 8],
];
const FIRST = ['Maya', 'Leo', 'Ines', 'Noor', 'Jonas', 'Priya', 'Theo', 'Lucia', 'Omar', 'Hana', 'Felix', 'Zoe', 'Mateo', 'Anya', 'Kai', 'Nina', 'Elio', 'Freya', 'Ravi', 'Lena',
  'Milo', 'Sana', 'Ezra', 'Tess', 'Arlo', 'Yuki', 'Nico', 'Alma', 'Remy', 'Dara', 'Otto', 'Ivy', 'Luca', 'Esme', 'Tariq', 'Juno', 'Silas', 'Mira', 'Emil', 'Cleo'];
// firmware versions, and how many days ago each came out
const VERSIONS = [['0.9.42', 2], ['0.9.41', 9], ['0.9.40', 21], ['0.9.39', 43], ['0.9.37', 74], ['0.9.34', 118], ['0.9.28', 190], ['0.9.21', 280], ['0.9.14', 400]];

export function makeDemo(now, { sticks: COUNT = 1000, owners: OWNERS = 700 } = {}) {
  // ---------- owners ----------
  const weights = TOWNS.reduce((t, x) => t + x[6], 0);
  const townOf = (u) => { let w = u * weights; for (const t of TOWNS) { w -= t[6]; if (w < 0) return t; } return TOWNS[0]; };
  const owners = [{ name: 'You', town: TOWNS[1], has: 12 }];
  for (let i = 1; i < OWNERS; i++) owners.push({ name: `${FIRST[i % FIRST.length]} ${String.fromCharCode(65 + (Math.floor(i / FIRST.length) * 7 + i * 3) % 26)}.${i >= 520 ? ` ${Math.floor(i / 9) % 90 + 10}` : ''}`, town: townOf(rnd(i, 7, 7)), has: 1 });
  // a few camps and collectors own many; most own one
  let spare = COUNT - owners.reduce((t, o) => t + o.has, 0);
  for (let i = 1; spare > 0 && i < OWNERS; i++) {
    const u = rnd(i, 8, 8), more = Math.min(spare, i < 16 ? 4 + Math.floor(u * 12) : u < 0.2 ? 1 : 0);
    owners[i].has += more; spare -= more;
  }
  owners[1].has += Math.max(0, spare);

  // ---------- sticks and their habits ----------
  const sticks = [];
  owners.forEach((o, oi) => {
    for (let k = 0; k < o.has; k++) {
      const i = sticks.length, seed = i * 7919 + 13, u = (n) => rnd(seed, n, 0), tz = o.town[3];
      const mine = oi === 0, born = mine ? 120 + k * 9 : Math.floor(420 * u(1) ** 1.5) + 1;
      const camp = o.has >= 5 && !mine;
      sticks.push({
        i, seed, tz, owner: o.name, town: o.town, mine,
        id: `d3${(0x100000 + i * 2654435761 % 0xefffff).toString(16).slice(-6)}${(0x1000 + i).toString(16)}`.slice(0, 12).padEnd(12, '0'),
        number: mine ? String(k + 1).padStart(2, '0') : null, name: mine ? `Stick ${String(k + 1).padStart(2, '0')}` : null, place: mine ? (k < 5 ? 'show' : k < 10 ? 'home' : 'bench') : null,
        kind: u(2) < 0.72 || mine ? 'pvc' : 'wood', leds: u(2) < 0.72 || mine ? 597 : 365, slot: (k % 10) + 1,
        born, never: !mine && u(3) < 0.03, dead: !mine && u(4) < 0.07 && born > 20 ? 8 + Math.floor(u(5) * (born - 12)) : null,
        always: u(6) < 0.04, use: mine ? 0.8 : Math.min(0.92, 0.06 + (camp ? 0.2 : 0) + 0.9 * u(7) ** 2.2),
        start: 19 + bell(seed, 8) * 1.6, len: Math.max(0.7, 2.6 * Math.exp(bell(seed, 9) * 0.45)), lit: 0.7 + 0.3 * u(10),
        song: u(11) < 0.35 ? 0.05 + 0.2 * u(12) : 0, game: u(13) < 0.2 ? 0.03 + 0.12 * u(14) : 0, desk: u(15) < 0.03 ? 0.1 + 0.5 * u(16) : 0,
        rssi: Math.round(Math.max(-90, Math.min(-41, -62 + bell(seed, 17) * 9))), heapMin: Math.round(u(18) < 0.04 ? 43000 + u(19) * 4500 : 54000 + bell(seed, 20) * 3500),
        flaky: u(21) < 0.03, sags: u(22) < 0.05, lag: u(23) < 0.12 ? Infinity : u(23) < 0.5 ? Math.floor(u(24) * 3) : Math.floor(2 + u(24) ** 2 * 40), test: u(25) < 0.008,
        back: u(26) < 0.003,
      });
    }
  });

  // ---------- evenings: one stretch a day when the stick is on ----------
  // the firmware a stick is on `ago` days back: each new version reaches it after its own delay
  const versionAt = (s, ago) => {
    const stuck = s.lag === Infinity;
    for (const [v, out] of VERSIONS) if (stuck ? out >= s.born : out - s.lag >= ago) return v;
    return VERSIONS.at(-1)[0];
  };
  // one version had a bad week: sticks on it crash more, whoever owns them
  const SHAKY = '0.9.40';
  const midnight = (s, d) => Math.floor((now + s.tz * HOUR) / DAY) * DAY - d * DAY - s.tz * HOUR;      // the stick's own midnight, d days ago
  function evening(s, d) {
    if (s.never || d > s.born || d > YEAR || (s.dead !== null && d < s.dead)) return null;
    const r = (k) => rnd(s.seed, d, k), m = midnight(s, d), weekday = new Date((m + s.tz * HOUR + 12 * HOUR) * 1000).getUTCDay(), weekend = weekday === 5 || weekday === 6;
    if (r(1) > (s.always ? 0.97 : Math.min(0.97, s.use * (weekend ? 1.7 : 1)))) return null;
    const start = s.always ? 6 + r(2) * 3 : Math.max(0, Math.min(23.4, s.start + (r(2) - 0.5) * 3 + (weekend ? 0.6 : 0)));
    const len = s.always ? 14 + r(3) * 6 : Math.max(0.5, Math.min(9, s.len * (0.5 + r(3) * 1.2) * (weekend ? 1.25 : 1)));
    const t0 = Math.round(m + start * HOUR), t1 = Math.round(t0 + len * HOUR);
    if (t0 >= now) return null;
    return { t0, t1, lit: s.lit * (0.86 + 0.14 * r(4)), crash: (s.flaky && r(5) < 0.07) || (r(7) < 0.14 && versionAt(s, d) === SHAKY), sag: s.sags && r(6) < 0.1 };
  }
  for (const s of sticks) {
    s.eves = [];
    for (let d = Math.min(s.born, YEAR); d >= 0; d--) { const e = evening(s, d); if (e) s.eves.push(e); }
    s.first = s.eves.length ? s.eves[0].t0 + 30 : null;
  }
  // a stick's counters as they stood at `t`
  function counters(s, t) {
    const c = { on: 0, lit: 0, song: 0, game: 0, desk: 0, fx: 0, starts: 0, bad: 0, crash: 0, sag: 0, checkins: 0 };
    for (const e of s.eves) {
      if (e.t0 >= t) break;
      const on = Math.min(t, e.t1) - e.t0, lit = on * e.lit;
      c.on += on; c.lit += lit; c.song += lit * s.song; c.game += lit * s.game; c.desk += lit * s.desk;
      c.starts++; if (e.crash) { c.crash++; c.bad++; c.starts++; } if (e.sag) { c.sag++; c.bad++; c.starts++; }
      c.checkins += 1 + Math.floor(on / STEP);
    }
    c.fx = c.lit - c.song - c.game - c.desk;
    for (const k of ['on', 'lit', 'song', 'game', 'desk', 'fx']) c[k] = Math.round(c[k]);
    return c;
  }
  function state(s) {
    const last = s.eves.at(-1);
    if (!last) return { last_seen: null, up: null, ago: null };
    const on = last.t1 > now, seen = on ? now - ((now - last.t0) % STEP) - Math.floor(rnd(s.seed, 5, 5) * 40) : last.t1 - ((last.t1 - last.t0) % STEP);
    return { last_seen: Math.min(now, seen), up: seen - last.t0, ago: Math.floor((now - seen) / DAY) };
  }

  // when a stick last checked in at or before `t`; its first check-in when it had none by then
  function lastAt(s, t) {
    let at = null;
    for (const e of s.eves) {
      if (e.t0 + 30 > t) break;
      const end = Math.min(t, e.t1);
      at = Math.max(e.t0 + 30, end - ((end - e.t0) % STEP));
    }
    return at ?? s.first;
  }

  // ---------- the fleet hour by hour ----------
  const base = Math.floor(now / HOUR) * HOUR - YEAR * DAY, COLS = ['at', 'checkins', 'sticks', 'fresh', 'on_s', 'lit_s', 'fx_s', 'song_s', 'game_s', 'desk_s', 'power', 'restart', 'crash', 'brownout', 'other'];
  const hours = Object.fromEntries(COLS.map((c) => [c, new Float64Array(YEAR * 24 + 1)]));
  for (const s of sticks) {
    s.eves.forEach((e, n) => {
      const end = Math.min(e.t1, now);
      for (let h = Math.floor(e.t0 / HOUR) * HOUR; h < end; h += HOUR) {
        const i = (h - base) / HOUR;
        if (i < 0) continue;
        const on = Math.min(end, h + HOUR) - Math.max(e.t0, h), lit = on * e.lit;
        hours.sticks[i]++; hours.checkins[i] += Math.max(1, Math.round(on / STEP)); hours.on_s[i] += on; hours.lit_s[i] += lit;
        hours.song_s[i] += lit * s.song; hours.game_s[i] += lit * s.game; hours.desk_s[i] += lit * s.desk; hours.fx_s[i] += lit * (1 - s.song - s.game - s.desk);
        if (h <= e.t0) { hours.power[i]++; if (!n) hours.fresh[i]++; if (e.crash) hours.crash[i]++; if (e.sag) hours.brownout[i]++; }
      }
    });
  }

  // ---------- the server's answers ----------
  const places = [{ id: 'show', name: 'Show', note: null, keeper: null, wants: null }, { id: 'home', name: 'Home wall', note: null, keeper: null, wants: null }, { id: 'bench', name: 'Bench', note: null, keeper: null, wants: null }];
  // how hard its LEDs worked: some habits of its own again, and nothing from a stick that updates late
  function worn(s, c, day = Math.floor(now / DAY) * DAY) {
    const none = !c || s.lag > 20, lit = none ? 0 : c.lit, u = (n) => rnd(s.seed, n, 77), drive = 0.008 + 0.045 * u(1) ** 2, hard = u(2);
    const spread = [0.55 - 0.45 * hard, 0.3, 0.1 + 0.2 * hard, 0.04 + 0.15 * hard, 0.01 + 0.1 * hard], v = (n) => (none ? null : Math.round(n));
    return { wear_day: v(day), wear_on_s: v(c ? c.on : 0), wear_lit_s: v(lit), wear_red_s: v(lit * drive * (0.7 + u(3))), wear_green_s: v(lit * drive * (0.3 + u(4))), wear_blue_s: v(lit * drive * (0.7 + u(5))),
      wear_zones: none ? null : JSON.stringify(Array.from({ length: 8 }, (_, z) => Math.round(lit * drive * (1 + 0.35 * u(6) * Math.cos(z / 7 * Math.PI) + 0.1 * u(10 + z))))),
      wear_levels: none ? null : JSON.stringify(spread.map((x) => Math.round(lit * x))) };
  }
  function row(s, from, before) {
    const c = counters(s, now), a = counters(s, Math.max(from, s.first ?? from)), b = counters(s, Math.max(before, s.first ?? before)), st = state(s);
    const seen = st.last_seen !== null;
    return {
      id: s.id, confirmed: 1, first_seen: s.first, last_seen: st.last_seen, checkins: c.checkins, fw: seen ? versionAt(s, st.ago) : null, channel: seen ? 'stable' : null,
      release: seen ? (s.test ? 0 : 1) : null, rolled_back: s.back && seen ? '0.9.42' : null, slot: seen ? s.slot : null, grp: seen ? 'main' : null, leds: seen ? s.leds : null, up: st.up,
      rssi: seen ? s.rssi + Math.round(bell(s.seed, 30) * 2) : null, heap: seen ? 80000 + Math.round(bell(s.seed, 31) * 1500) : null, heap_min: seen ? s.heapMin : null,
      on_s: c.on, lit_s: c.lit, fx_s: c.fx, song_s: c.song, game_s: c.game, desk_s: c.desk,
      starts_power: c.starts - c.bad, starts_restart: Math.floor(c.starts / 9), starts_crash: c.crash, starts_brownout: c.sag, starts_other: 0, last_start: seen ? (s.eves.at(-1).crash ? 'crash' : s.eves.at(-1).sag ? 'brownout' : 'power') : null,
      city: seen ? s.town[0] : null, region: seen ? s.town[1] : null, country: seen ? s.town[2] : null, lat: seen ? s.town[4] : null, lon: seen ? s.town[5] : null,
      number: s.number, name: s.name, kind: s.kind, length_m: s.kind === 'pvc' ? 1.52 : 1.2, lit_m: null, place: s.place, for_place: null, keeper: s.owner, status: s.mine ? 'in use' : 'given',
      conflict_at: s.i === 2 ? now - 5 * HOUR : null, has_key: seen ? 1 : 0,
      owner: s.first && s.owner ? s.owner : null, owner_email: null, linked_at: s.first && s.owner ? s.first : null, shares: s.first && s.owner ? 1 : null, linked_slot: null,
      then_at: seen ? lastAt(s, from) : null, then_on_s: seen ? a.on : null, then_lit_s: seen ? a.lit : null, then_fx_s: seen ? a.fx : null, then_song_s: seen ? a.song : null,
      then_game_s: seen ? a.game : null, then_desk_s: seen ? a.desk : null, then_unplanned: seen ? a.bad : null,
      ...worn(s, seen ? c : null),
      before_at: seen ? lastAt(s, before) : null, before_on_s: seen ? b.on : null, before_lit_s: seen ? b.lit : null, before_unplanned: seen ? b.bad : null,
    };
  }
  // each firmware version over the time looked at, as the server adds it up from check-ins
  function versions(from) {
    const all = new Map(), of = (fw) => all.get(fw) || all.set(fw, { fw, checkins: 0, on_s: 0, steady_s: 0, crash: 0, brownout: 0, other: 0, went_back: 0, heap_low: null }).get(fw);
    for (const s of sticks) {
      for (const e of s.eves) {
        const on = Math.min(now, e.t1) - Math.max(e.t0, from);
        if (on <= 0) continue;
        const v = of(versionAt(s, Math.floor((now - e.t0) / DAY))), hit = e.crash && e.t0 >= from;
        v.checkins += 1 + Math.floor(on / STEP); v.on_s += on; v.steady_s += hit ? Math.max(0, on - STEP) : on;
        if (hit) v.crash++; if (e.sag && e.t0 >= from) v.brownout++;
        v.heap_low = Math.min(v.heap_low ?? s.heapMin, s.heapMin);
      }
      if (s.back && s.eves.length) of(VERSIONS[0][0]).went_back++;
    }
    const cols = ['fw', 'checkins', 'on_s', 'steady_s', 'crash', 'brownout', 'other', 'went_back', 'heap_low'];
    return { cols, rows: [...all.values()].map((v) => cols.map((c) => v[c])) };
  }
  // the notes the owner's own sticks would have sent
  function notes() {
    const list = [], mine = sticks.filter((s) => s.mine);
    for (const s of mine) {
      for (const e of s.eves.slice(-40)) {
        if (e.crash) list.push({ at: e.t0 + 90, stick: s.id, kind: 'crash', level: 'high', title: `${s.name} restarted by itself`, body: '', sent: 1 });
        if (e.sag) list.push({ at: e.t0 + 90, stick: s.id, kind: 'brownout', level: 'normal', title: `${s.name} lost power for a moment`, body: '', sent: 1 });
      }
    }
    list.push({ at: now - 5 * HOUR, stick: mine[2].id, kind: 'conflict', level: 'high', title: `${mine[2].name}: a second key`, body: '', sent: 1 });
    return { on: true, list: list.filter((n) => n.at <= now).sort((x, y) => y.at - x.at).slice(0, 30) };
  }
  function fleet(from) {
    const before = from - (now - from), rows = sticks.map((s) => row(s, from, before)), cols = Object.keys(rows[0]);
    return { now, from, before, every: STEP, who: 'made-up', statuses: ['building', 'in use', 'earmarked', 'given', 'test', 'retired'], places, sticks: { cols, rows: rows.map((r) => cols.map((c) => r[c])) },
      versions: versions(from), alerts: notes() };
  }
  function series(from, to) {
    const first = from - (from % HOUR), before = first - Math.round((to - from) / HOUR) * HOUR, rows = [], prev = Object.fromEntries(COLS.slice(1).map((c) => [c, 0]));
    for (let h = Math.max(base, before); h < to; h += HOUR) {
      const i = (h - base) / HOUR;
      if (!hours.checkins[i]) continue;
      if (h >= first) rows.push(COLS.map((c) => (c === 'at' ? h : Math.round(hours[c][i]))));
      else for (const c of COLS.slice(1)) prev[c] = c === 'sticks' ? Math.max(prev[c], hours[c][i]) : prev[c] + Math.round(hours[c][i]);
    }
    return { now, from, to, cols: COLS, rows, prev };
  }
  function stick(id, from, tz) {
    const s = sticks.find((x) => x.id === id);
    if (!s) return null;
    const single = Math.max(from, now - 31 * DAY), full = Object.fromEntries(fleet(now - 7 * DAY).sticks.cols.map((c, i) => [c, row(s, now - 7 * DAY, now - 14 * DAY)[c]]));
    const at = (t, e) => {
      const c = counters(s, t), wobble = Math.round(bell(s.seed + Math.floor(t / STEP), 40) * 3);
      return { at: t, seq: c.checkins, fw: versionAt(s, Math.floor((now - t) / DAY)), up: t - e.t0, rssi: Math.max(-95, Math.min(-35, s.rssi + wobble)), heap: 80000 + wobble * 600, heap_min: s.heapMin + Math.max(0, 2500 - Math.floor((t - e.t0) / 4)),
        on_s: c.on, lit_s: c.lit, fx_s: c.fx, song_s: c.song, game_s: c.game, desk_s: c.desk, starts: c.starts, unplanned: c.bad, city: s.town[0] };
    };
    const checkins = [], days = new Map();
    for (const e of s.eves) {
      if (e.t1 < from) continue;
      for (let t = e.t0 + 30; t <= Math.min(e.t1, now); t += STEP) {
        if (t < from) continue;
        const c = at(t, e);
        if (t >= single) checkins.push(c);
        const day = Math.floor((t + tz) / DAY), d = days.get(day) || { day, checkins: 0, rssi_low: 0, rssi: c.rssi, heap_min: c.heap_min };
        days.set(day, { ...d, ...c, day, checkins: d.checkins + 1, rssi_low: Math.min(d.rssi_low || 0, c.rssi), heap_min: Math.min(d.heap_min, c.heap_min) });
      }
    }
    const before = counters(s, from), events = [], wear = [];
    for (let d = Math.floor(from / DAY) * DAY; d < now; d += DAY) {
      const w = worn(s, s.first && s.first < d + DAY ? counters(s, Math.min(now, d + DAY)) : null, d);
      if (w.wear_day !== null) wear.push(Object.fromEntries(Object.entries(w).map(([k, v]) => [k.slice(5), v])));
    }
    if (s.first) events.push({ at: s.first, kind: 'first', detail: versionAt(s, s.born) });
    VERSIONS.forEach(([v, out], k) => { const day = out - s.lag; if (s.lag !== Infinity && k < VERSIONS.length - 1 && day < s.born && day >= (s.dead ?? 0)) events.push({ at: now - day * DAY, kind: 'firmware', detail: `${VERSIONS[k + 1][0]} to ${v}` }); });
    for (const e of s.eves) { if (e.crash) events.push({ at: e.t0 + 60, kind: 'crash', detail: '1' }); if (e.sag) events.push({ at: e.t0 + 60, kind: 'brownout', detail: '1' }); }
    events.sort((x, y) => y.at - x.at);
    return { now, from, single, tz, stick: { ...full, confirmed: !!full.confirmed, has_key: !!full.has_key, release: full.release === null ? null : !!full.release, tz: null, built: null, note: s.mine ? null : 'Made up.', parts: [], history: [] },
      base: s.first && s.first < from ? { at: from - 1, on_s: before.on, lit_s: before.lit, fx_s: before.fx, song_s: before.song, game_s: before.game, desk_s: before.desk, starts: before.starts, unplanned: before.bad } : null,
      checkins: checkins.reverse().slice(0, 1600), days: from < single ? [...days.values()].sort((x, y) => x.day - y.day) : null, events: events.slice(0, 100), wear };
  }

  // the page asks by address, as it asks the server
  return (path) => {
    const url = new URL(path, 'http://demo'), q = (k, otherwise) => (url.searchParams.has(k) ? Number(url.searchParams.get(k)) : otherwise);
    if (url.pathname === '/api/fleet') return fleet(q('from', now - 7 * DAY));
    if (url.pathname === '/api/series') return series(q('from', now - 7 * DAY), q('to', now));
    const one = /^\/api\/stick\/([0-9a-f]{12})$/.exec(url.pathname);
    return one ? stick(one[1], q('from', now - 8 * DAY), q('tz', 0)) : null;
  };
}
