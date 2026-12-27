-- Builds the fleet's hourly totals (the `hours` table) again from the single check-ins that are
-- still kept. Only for a database that took check-ins before it had hourly totals:
--   npx wrangler d1 execute sticks-fleet --remote --file tools/hours-from-checkins.sql
-- It follows the same rules as added() in worker.js, with one loss: a single check-in keeps how
-- many starts nobody asked for, not their cause, so those all land under `other` here, and the
-- rest under `power`. It clears `hours` first, so do not run it on a database whose check-ins have
-- already been thinned out (older than KEEP_DAYS): the hours before that would be lost.
DELETE FROM hours;
INSERT INTO hours (at, checkins, sticks, fresh, on_s, lit_s, fx_s, song_s, game_s, desk_s, power, restart, crash, brownout, other)
SELECT at - at % 3600, COUNT(*), COUNT(DISTINCT stick), SUM(p_at IS NULL),
  SUM(MIN(room, CASE WHEN p_at IS NOT NULL AND on_s >= p_on THEN on_s - p_on ELSE on_s END)),
  SUM(MIN(room, CASE WHEN p_at IS NOT NULL AND lit_s >= p_lit THEN lit_s - p_lit ELSE lit_s END)),
  SUM(MIN(room, CASE WHEN p_at IS NOT NULL AND fx_s >= p_fx THEN fx_s - p_fx ELSE fx_s END)),
  SUM(MIN(room, CASE WHEN p_at IS NOT NULL AND song_s >= p_song THEN song_s - p_song ELSE song_s END)),
  SUM(MIN(room, CASE WHEN p_at IS NOT NULL AND game_s >= p_game THEN game_s - p_game ELSE game_s END)),
  SUM(MIN(room, CASE WHEN p_at IS NOT NULL AND desk_s >= p_desk THEN desk_s - p_desk ELSE desk_s END)),
  SUM(CASE WHEN p_at IS NULL THEN 0 ELSE MAX(0, (starts - unplanned) - (p_starts - p_unplanned)) END), 0, 0, 0,
  SUM(CASE WHEN p_at IS NULL THEN 0 ELSE MAX(0, unplanned - p_unplanned) END)
FROM (
  SELECT stick, at, on_s, lit_s, fx_s, song_s, game_s, desk_s, starts, unplanned,
    LAG(at) OVER w AS p_at, LAG(on_s) OVER w AS p_on, LAG(lit_s) OVER w AS p_lit, LAG(fx_s) OVER w AS p_fx, LAG(song_s) OVER w AS p_song,
    LAG(game_s) OVER w AS p_game, LAG(desk_s) OVER w AS p_desk, LAG(starts) OVER w AS p_starts, LAG(unplanned) OVER w AS p_unplanned,
    -- a counter cannot grow faster than the clock; a first check-in counts this run only
    MAX(0, COALESCE(at - LAG(at) OVER w, up)) AS room
  FROM checkins WINDOW w AS (PARTITION BY stick ORDER BY at)
)
GROUP BY at - at % 3600;
