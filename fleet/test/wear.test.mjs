// Checks how the dashboard reads a stick's wear (public/wear.js): node fleet/test/wear.test.mjs
import { FAR_YEARS, LEVELS, RATED_H, lifeWords, wearOf } from '../public/wear.js';

let fails = 0;
const expect = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };
const near = (a, b) => Math.abs(a - b) < 1e-6 * Math.max(1, Math.abs(b));
const now = 1_800_000_000, H = 3600, D = 86400;
const s = { last_seen: now, on_s: 200 * H, lit_s: 100 * H, then_at: now - 10 * D, then_lit_s: 50 * H,
  wear_red_s: 1 * H, wear_green_s: 0, wear_blue_s: 2 * H, wear_zones: JSON.stringify([H, H, H, H, H, H, H, 9 * H]), wear_levels: JSON.stringify([10 * H, 10 * H, 0, 0, 0]) };

let w = wearOf(s, now);
expect(near(w.used, 100 / RATED_H) && w.onS === 200 * H, 'lit hours count against the rated hours');
expect(near(w.perDay, 5 * H) && w.days > 0 && near(w.years, (RATED_H - 100) / 5 / 365.25), 'the pace is the time looked at, and the rest follows from it');
expect(w.counted === 20 * H && near(w.drive, 0.05), 'the average drive is full-brightness time over the lit time it was counted in');
expect(near(w.fullS, 5 * H), 'lit time from before the counting is taken to be like the rest');
expect(w.hardest.zone === 7 && near(w.hardest.times, 4.5), 'the hardest-worked part is found');
expect(w.levels.length === LEVELS.length, 'a name for every level');

w = wearOf({ ...s, wear_zones: null, wear_levels: null, wear_red_s: null, wear_green_s: null, wear_blue_s: null }, now);
expect(w.used > 0 && w.years > 0 && w.counted === 0 && w.drive === null && w.fullS === null && w.hardest === null, 'older firmware: hours only, and no brightness made up');
expect(wearOf({ ...s, last_seen: null }, now) === null, 'a stick that never checked in has no wear');
expect(wearOf({ ...s, then_at: now - D }, now).years === null, 'a day is too short to tell a pace');
expect(wearOf({ ...s, then_lit_s: s.lit_s }, now).years === Infinity, 'a stick that is not used does not wear');
const dark = wearOf({ ...s, wear_red_s: 0, wear_blue_s: 0, wear_zones: '[0,0,0,0,0,0,0,0]' }, now);
expect(dark.drive === 0 && dark.hardest === null, 'a glow too faint to count is no part in particular');
expect(wearOf({ ...s, lit_s: RATED_H * H * 2 }, now).years === 0, 'past the rated hours nothing is left');
expect(lifeWords(null) === null && lifeWords(Infinity) === `${FAR_YEARS}+ years` && lifeWords(6.2) === 'about 6 years' && lifeWords(0.66) === 'about 8 months' && lifeWords(0) === 'under a month', 'said in round numbers');
console.log(fails ? `\n${fails} FAILED` : '\nall passed');
process.exit(fails ? 1 : 0);
