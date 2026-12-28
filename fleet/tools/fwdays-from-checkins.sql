-- Builds each firmware version's days (the `fwdays` table) again from the single check-ins that are
-- still kept. Only for a database that took check-ins before it kept those days:
--   npx wrangler d1 execute sticks-fleet --remote --file tools/fwdays-from-checkins.sql
-- It follows the same rules as the worker, with two losses: a single check-in keeps how many
-- starts nobody asked for, not their cause, so those all land under `other` (none under `crash`
-- or `brownout`, so a power dip counts against the version here), and which version a stick went
-- back from is not kept at all. It clears `fwdays` first, so do not run it on a database whose
-- check-ins have already been thinned out (older than KEEP_DAYS).
DELETE FROM fwdays;
INSERT INTO fwdays (fw, day, checkins, on_s, steady_s, crash, brownout, other, went_back, heap_low)
SELECT fw, at - at % 86400, COUNT(*), SUM(grew), SUM(CASE WHEN bad > 0 THEN 0 ELSE grew END), 0, 0, SUM(bad), 0, MIN(heap_min)
FROM (
  SELECT fw, at, heap_min,
    MIN(room, CASE WHEN p_at IS NOT NULL AND on_s >= p_on THEN on_s - p_on ELSE on_s END) AS grew,
    CASE WHEN p_at IS NULL THEN 0 ELSE MAX(0, unplanned - p_unplanned) END AS bad
  FROM (
    SELECT fw, at, heap_min, on_s, unplanned,
      LAG(at) OVER w AS p_at, LAG(on_s) OVER w AS p_on, LAG(unplanned) OVER w AS p_unplanned,
      -- a counter cannot grow faster than the clock; a first check-in counts this run only
      MAX(0, COALESCE(at - LAG(at) OVER w, up)) AS room
    FROM checkins WINDOW w AS (PARTITION BY stick ORDER BY at)
  )
  WHERE fw IS NOT NULL
)
GROUP BY fw, at - at % 86400;
