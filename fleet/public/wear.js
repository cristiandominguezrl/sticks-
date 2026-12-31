// How worn a stick is, from what it counted about itself (firmware/src/fleetlog.h), and how long it
// may last. The counts are measured. The lifespan is an estimate, and only as good as RATED_H.

// Hours a WS2812B strip is sold as lasting. A strip maker's figure (BTF-Lighting: "Average Life (hrs):
// 50000"), given without the brightness or warmth it holds for; the LED maker's own data sheet names none.
export const RATED_H = 50000;
const RATED_S = RATED_H * 3600;
export const FAR_YEARS = 20;         // no estimate says more than this: solder, plugs and chips have no figure at all
const ENOUGH_S = 3 * 86400;          // the pace is told from at least this many days
export const LEVELS = ['Under 10%', '10 to 25%', '25 to 50%', '50 to 75%', 'Over 75%'];   // of the most the stick's supply allows
const DAY = 86400, YEAR_S = 365.25 * DAY;

const list = (v) => { if (Array.isArray(v)) return v; try { const a = JSON.parse(v); return Array.isArray(a) ? a : null; } catch { return null; } };
const sum = (a) => a.reduce((t, v) => t + v, 0);

// `s`: a stick as the dashboard has it. Null for one that has not checked in.
// Measured:  litS, onS       seconds showing light and powered, over its whole life
//            used            litS as a share of the rated hours, whatever the brightness: the careful reading
//            counted         seconds lit since it counts brightness, 0 on firmware before 0.9.52
//            levels, zones, colors    see worker.js; zones and colors are seconds at full brightness
//            drive           how hard the LEDs ran while lit, on average, as a share of full white
//            hardest         the part that worked hardest: { zone (0 is the bottom), times } against the average part
// Estimated: perDay          seconds lit a day, over the time looked at; null when that is too short to tell
//            days            how many days that pace is told from: fewer than were asked for on a newly linked stick
//            years           until it has been lit for the rated hours at that pace; Infinity when it is not used
//            fullS           seconds at full brightness its LEDs' work comes to, with the time before it counted
//                            taken to have been like the time since
export function wearOf(s, now) {
  if (!s.last_seen || s.lit_s === null || s.lit_s === undefined) return null;
  const w = { litS: s.lit_s, onS: s.on_s, used: s.lit_s / RATED_S, counted: 0, levels: null, zones: null, colors: null, drive: null, hardest: null, fullS: null, perDay: null, days: null, years: null };
  const from = s.then_at, span = from ? now - from : 0;
  if (span >= ENOUGH_S) {
    w.days = Math.round(span / DAY);
    w.perDay = Math.max(0, s.lit_s - s.then_lit_s) / (span / DAY);
    w.years = w.perDay > 0 ? Math.max(0, RATED_S - s.lit_s) / w.perDay * DAY / YEAR_S : Infinity;
  }
  const levels = list(s.wear_levels), zones = list(s.wear_zones);
  if (levels && zones && sum(levels) > 0) {
    w.counted = sum(levels); w.levels = levels; w.zones = zones;
    w.colors = [s.wear_red_s, s.wear_green_s, s.wear_blue_s];
    const full = sum(w.colors) / 3, average = sum(zones) / zones.length, top = zones.indexOf(Math.max(...zones));
    w.drive = full / w.counted;
    w.fullS = w.drive * Math.max(s.lit_s, w.counted);
    if (average > 0) w.hardest = { zone: top, times: zones[top] / average };
  }
  return w;
}
// "20+ years", "about 6 years", "about 8 months"
export function lifeWords(years) {
  if (years === null) return null;
  if (years >= FAR_YEARS) return `${FAR_YEARS}+ years`;
  if (years >= 1.5) return `about ${Math.round(years)} years`;
  const months = Math.round(years * 12);
  return months < 1 ? 'under a month' : months === 1 ? 'about a month' : `about ${months} months`;
}
