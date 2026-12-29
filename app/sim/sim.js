// Sticks! effects simulator: the current effects (v1/, a copy of the released ones) next to the
// V2 effects (the app's own effects.js), run through the firmware's output steps and drawn on the
// spiral-wound strip as seen from the front. Beside it, a note per effect, saved in the page's
// database (notes/<effect id>) as the viewer types.
{
  const local = location.pathname.includes('/app/sim/');
  const [M1, M2, IN, F2] = await Promise.all([import('./v1/effects.js'), import(local ? '../web/js/effects.js' : './v2/effects.js'), import('./intent.js'), import(local ? '../web/js/fx2.js' : './v2/fx2.js')]);

  const STICKS = {
    pvc: { name: 'PVC 5 ft', n: 597, L: 5.21, dia: 28.2, length: 1524, top: 6, supply: 2600 },
    short: { name: '4 ft', n: 400, L: 4.35, dia: 23.7, length: 1219, top: 25, supply: 2600 },
    big: { name: '6 ft', n: 1008, L: 6.12, dia: 33.2, length: 1803, top: 25, supply: 3000 },
  };
  const PITCH = { pvc: 10.33, short: 10.7, big: 10.7 };
  const COLORS = [{ id: 'auto', name: 'Auto', rgb: null, css: '' }, ...M1.PALETTE, { id: 'white', name: 'White', rgb: [1, 0.9, 0.78], css: '#fff1d6' }];

  const fxList = M2.EFFECTS.filter((e) => e.group !== 'sync');
  const v1ById = Object.fromEntries(M1.EFFECTS.map((e) => [e.id, e]));
  const kinetic = () => !v1ById[S.fx];
  const label = () => S.fx === 'refrain' ? 'Refrain' : fxList.find((e) => e.id === S.fx)?.group === 'dark' ? 'Dark Room' : 'Kinetic';
  const viewMode = () => kinetic() ? 'v2' : S.view;
  const hasV2 = (e) => v1ById[e.id] && String(v1ById[e.id].fn) !== String(e.fn);

  const S = { fx: 'rainbow', stick: 'pvc', count: 3, view: 'both', color: 'auto', speed: 1, bpm: 122, playing: true, wake: 420, bed: 1350 };
  try { Object.assign(S, JSON.parse(localStorage.getItem('sticks-sim') || '{}')); } catch (e) { /* none */ }
  if (!fxList.some((e) => e.id === S.fx)) S.fx = 'rainbow';
  // the note box: which effect it holds, its verdict, and whether it has edits not yet sent
  let noteId = null, verdict = '', dirty = false;
  const noteBox = document.getElementById('note');
  // a republished page reloads: pick up where the viewer was, unsent note included
  const hot = self.claude?.hot;
  const hotData = await new Promise((done) => {
    let once = false; const fin = (d) => { if (!once) { once = true; done(d || {}); } };
    if (hot?.ready) { hot.ready(fin); setTimeout(() => fin(hot.data), 1500); } else fin(hot?.data);
  });
  Object.assign(S, hotData.S || {});
  if (!STICKS[S.stick]) S.stick = 'pvc';   // a size saved under an earlier name
  let restored = hotData.draft || null;
  hot?.snapshot?.(() => ({ S: { ...S }, draft: dirty && noteId ? { id: noteId, text: noteBox.value, verdict } : restored }));
  const fromHash = () => { const h = location.hash.slice(1); if (fxList.some((e) => e.id === h)) S.fx = h; };
  fromHash();
  if (matchMedia('(prefers-reduced-motion: reduce)').matches) S.playing = false;
  const save = () => { try { localStorage.setItem('sticks-sim', JSON.stringify({ ...S, playing: undefined })); } catch (e) { /* none */ } };

  const $ = (id) => document.getElementById(id);
  const cv = $('cv'), ctx = cv.getContext('2d');
  const glow = document.createElement('canvas'), gctx = glow.getContext('2d');
  const halo = document.createElement('canvas'), hctx = halo.getContext('2d');

  // ---------- controls
  function buttons(box, items, key, label = (x) => x.name) {
    box.innerHTML = items.map((x) => `<button type="button" data-v="${x.id}" aria-pressed="${String(S[key]) === String(x.id)}">${label(x)}</button>`).join('');
    box.onclick = (e) => {
      const b = e.target.closest('button'); if (!b) return;
      S[key] = typeof S[key] === 'number' ? +b.dataset.v : b.dataset.v;
      for (const x of box.children) x.setAttribute('aria-pressed', String(x === b));
      if (key === 'fx') try { history.replaceState(null, '', '#' + S.fx); } catch (err) { /* sandboxed */ }
      save(); layout();
    };
  }
  const fxLabel = (e) => `${e.name}${hasV2(e) ? '<span class="v2">V2</span>' : ''}<span class="dot" data-fx="${e.id}"></span>`;
  for (const [box, g] of [['fxMain', undefined], ['fxHoliday', 'holiday'], ['fxAudio', 'audio'], ['fxKinetic', 'kinetic'], ['fxDark', 'dark']]) {
    const list = fxList.filter((e) => e.group === g);
    buttons($(box), list, 'fx', fxLabel);
  }
  const pressFx = () => { for (const b of document.querySelectorAll('.fx button')) b.setAttribute('aria-pressed', String(b.dataset.v === S.fx)); };
  // one press state across the three effect rows, and the note box follows the effect
  for (const id of ['fxMain', 'fxHoliday', 'fxAudio', 'fxKinetic', 'fxDark']) $(id).addEventListener('click', () => { pressFx(); openNote(); });
  buttons($('stick'), Object.entries(STICKS).map(([id, s]) => ({ id, name: s.name })), 'stick');
  buttons($('count'), [1, 2, 3, 4].map((k) => ({ id: k, name: String(k) })), 'count');
  buttons($('view'), [{ id: 'both', name: 'Side by side' }, { id: 'v1', name: 'Now' }, { id: 'v2', name: 'V2' }], 'view');
  const sw = $('color');
  sw.innerHTML = COLORS.map((c) => `<button type="button" data-v="${c.id}" aria-label="${c.name}" aria-pressed="${S.color === c.id}" style="${c.css ? `background:${c.css}` : ''}">${c.id === 'auto' ? 'Auto' : ''}</button>`).join('');
  sw.onclick = (e) => {
    const b = e.target.closest('button'); if (!b) return;
    S.color = b.dataset.v; for (const x of sw.children) x.setAttribute('aria-pressed', String(x === b)); save();
  };
  const speed = $('speed'), bpm = $('bpm');
  speed.value = S.speed; bpm.value = S.bpm;
  const showVals = () => { $('speedV').textContent = `${(+speed.value).toFixed(2)}x`; $('bpmV').textContent = `${bpm.value} bpm`; };
  speed.oninput = () => { S.speed = +speed.value; showVals(); save(); };
  bpm.oninput = () => { S.bpm = +bpm.value; showVals(); save(); };
  showVals();
  const play = $('play');
  const drawPlay = () => { play.innerHTML = `<button type="button" aria-pressed="false">${S.playing ? 'Pause' : 'Play'}</button>`; };
  play.onclick = () => { S.playing = !S.playing; drawPlay(); };
  drawPlay();
  // the clock: now, a time picked on the slider (it then runs on), the whole day in 96 seconds, or
  // just before midnight for New Year's countdown
  const clock = $('clock'), tod = $('tod');
  clock.innerHTML = [['now', 'Now'], ['pick', 'Picked'], ['play', 'Play the day'], ['eve', '23:59:30']]
    .map(([v, n]) => `<button type="button" data-v="${v}" aria-pressed="${v === 'now'}">${n}</button>`).join('');
  const setClock = (mode, from) => {
    clockMode = mode;
    if (mode === 'eve') { const d = new Date(); d.setHours(23, 59, 30, 0); clockOff = d.getTime() - Date.now(); }
    else clockOff = 0;
    if (mode === 'pick' || mode === 'play') { pickFrom = from ?? wallNow(); pickAt = performance.now(); }
    for (const x of clock.children) x.setAttribute('aria-pressed', String(x.dataset.v === mode));
  };
  clock.onclick = (e) => { const b = e.target.closest('button'); if (b) setClock(b.dataset.v); };
  tod.oninput = () => { setClock(clockMode === 'play' ? 'play' : 'pick', +tod.value); };
  const p2 = (x) => String(x).padStart(2, '0'), hhmm = (m) => `${p2(Math.floor(m / 60) % 24)}:${p2(Math.floor(m % 60))}`;
  setInterval(() => {
    const w = wallNow();
    $('clockV').textContent = `${hhmm(w)}:${p2(Math.floor((w * 60) % 60))}`;
    $('todV').textContent = hhmm(w);
    if (document.activeElement !== tod) tod.value = String(Math.floor(w / 5) * 5);
  }, 250);
  // wake time and bedtime, as on the stick ("clock" command's wake and bed)
  const toMin = (v) => { const [h, m] = v.split(':').map(Number); return h * 60 + m; };
  $('wake').value = hhmm(S.wake); $('bed').value = hhmm(S.bed);
  $('wake').onchange = () => { if ($('wake').value) { S.wake = toMin($('wake').value); save(); } };
  $('bed').onchange = () => { if ($('bed').value) { S.bed = toMin($('bed').value); save(); } };
  // a goal reached: the stick that hears it picks the form for the hour (fx2.js ldForm), the same
  // goal again within 16 hours is an echo, and one at night is kept for a quarter hour after waking
  const GOALS = [{ id: 'teal', name: 'Teal goal', col: [0, 200 / 255, 180 / 255], css: '#00c8b4' }, { id: 'gold', name: 'Gold goal', col: [-1, 0, 0], css: '#ffb400' }];
  const FORMS = { 1: 'day fireworks', 2: 'evening willows', 3: 'a lantern', 5: 'one echo shell', 6: 'an echo willow', 7: 'a small echo lantern', 8: 'the morning show' };
  const cel = { form: 0, at: 0, col: [-1, 0, 0], pending: null, last: null };
  const celBox = $('cel'), celState = $('celState');
  celBox.innerHTML = GOALS.map((g) => `<button type="button" data-v="${g.id}"><span class="dot" style="background:${g.css};opacity:1"></span>${g.name}</button>`).join('');
  celBox.onclick = (e) => {
    const b = e.target.closest('button'); if (!b) return;
    const g = GOALS.find((x) => x.id === b.dataset.v);
    if (S.fx !== 'livingday') { S.fx = 'livingday'; pressFx(); openNote(); save(); }
    if (cel.form && tReal - cel.at < F2.LD_LEN[cel.form]) { celState.textContent = 'One is still playing: a stick ignores another until it ends.'; return; }
    const again = cel.last && cel.last.id === g.id && Date.now() - cel.last.ms < 16 * 3600e3;
    cel.last = { id: g.id, ms: Date.now() };
    const w = wallNow(), form = F2.ldForm({ wall: w, wake: S.wake, bed: S.bed, day: ldFeed(w).day }, again);
    if (form === 0) { cel.pending = g; celState.textContent = `Night: kept for the morning, it plays at ${hhmm(S.wake + 15)}.`; return; }
    cel.form = form; cel.at = tReal; cel.col = g.col;
    celState.textContent = `${hhmm(wallNow())}: ${FORMS[form]}, ${F2.LD_LEN[form]} s${again ? ' (the same goal again)' : ''}.`;
  };
  // what Living Day gets this frame (lights.cpp ldFeed)
  function ldFeed(wall) {
    if (cel.pending) {
      const T = F2.ldTimes({ wake: S.wake, bed: S.bed }), x = F2.ldRel(wall, T[0]);
      if (x >= 15 && x < 180) {
        cel.form = F2.LD_MORNING; cel.at = tReal; cel.col = cel.pending.col; cel.pending = null;
        celState.textContent = `${hhmm(wall)}: the morning show of last night's goal, ${F2.LD_LEN[F2.LD_MORNING]} s.`;
      } else if (x >= 180 && x < T[1]) cel.pending = null;
    }
    let e = -1;
    if (cel.form) { e = tReal - cel.at; if (e > F2.LD_LEN[cel.form] + 1) { cel.form = 0; e = -1; } }
    // the weather's day: the date of the last wake, so a bedtime after midnight keeps it
    const d = new Date(Date.now() + clockOff);
    const day = Math.floor((d.getTime() - d.getTimezoneOffset() * 60000) / 86400000) - (wall < S.wake - 30 ? 1 : 0);
    return { wake: S.wake, bed: S.bed, day, cel: e, celForm: cel.form, celCol: cel.col };
  }
  addEventListener('hashchange', () => { fromHash(); pressFx(); openNote(); });

  // ---------- notes: one document per effect, notes/<effect id>, written as the viewer types
  const VERDICTS = [{ id: 'good', name: 'Good' }, { id: 'tweak', name: 'Needs changes' }, { id: 'bad', name: "Doesn't work" }, { id: 'v1', name: 'Prefer V1' }];
  const verdictName = (v) => (VERDICTS.find((x) => x.id === v) || {}).name || '';
  const notes = {};                 // effect id -> the note as the store last gave it
  const unsent = {};                // effect id -> a note whose write failed, to send again
  const chain = {};                 // effect id -> the write in progress: one at a time per note
  const sent = {};                  // effect id -> the newest note this page sent, saved or not
  let db = null, live = false, storeOff = false, timer = 0, loadTimer = 0;
  const stateEl = $('saveState'), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const fxName = (id) => (fxList.find((e) => e.id === id) || {}).name || id;
  const when = (ms) => {
    const d = new Date(ms), today = new Date().toDateString() === d.toDateString();
    const t = d.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
    return today ? t : `${d.toLocaleDateString([], { month: 'short', day: 'numeric' })}, ${t}`;
  };
  const seenNow = () => {
    const c = COLORS.find((x) => x.id === S.color) || COLORS[0];
    const view = kinetic() ? ', ' + label() : S.view === 'both' ? '' : S.view === 'v1' ? ', V1 only' : ', V2 only';
    return `${STICKS[S.stick].name}, ${S.count} stick${S.count > 1 ? 's' : ''}, ${c.name}, speed ${(+S.speed).toFixed(2)}x${view}`;
  };
  let why = '';                     // why the last write failed
  function setState(text, err = false, retry = false) {
    stateEl.textContent = text;
    stateEl.classList.toggle('err', err);
    if (retry) {
      const b = document.createElement('button');
      b.type = 'button'; b.textContent = 'Try again';
      b.onclick = () => { for (const [id, body] of Object.entries(unsent)) send(id, body); };
      stateEl.append(b);
    }
  }
  const savedLine = (n) => (n && n.at ? `Saved ${when(n.at)}` : '');
  // the line under the box: a note that failed to save comes first, with Try again, until it is
  // saved; otherwise what the caller says, or when the open note was saved
  function status(msg) {
    const k = Object.keys(unsent);
    if (k.length) { setState(`Not saved (${k.length === 1 ? fxName(k[0]) : `${k.length} notes`}): ${why}.`, true, true); return; }
    setState(msg !== undefined ? msg : live ? savedLine(notes[noteId]) : '');
  }
  const vbox = $('verdict');
  vbox.innerHTML = VERDICTS.map((v) => `<button type="button" data-v="${v.id}" aria-pressed="false">${v.name}</button>`).join('');
  const pressVerdict = () => { for (const b of vbox.children) b.setAttribute('aria-pressed', String(b.dataset.v === verdict)); };
  vbox.onclick = (e) => {
    const b = e.target.closest('button'); if (!b || !noteId || noteBox.disabled) return;
    verdict = verdict === b.dataset.v ? '' : b.dataset.v;
    pressVerdict(); dirty = true; flush();
  };
  noteBox.addEventListener('input', () => {
    dirty = true; status('Not saved yet');
    clearTimeout(timer); timer = setTimeout(flush, 900);
  });
  noteBox.addEventListener('blur', () => flush());
  addEventListener('pagehide', () => flush());
  document.addEventListener('visibilitychange', () => { if (document.hidden) flush(); });

  // what the box shows: the open effect's note as stored, unless this page sent a newer one (still
  // on its way, or failed to save), so an older copy never replaces what was typed
  function showStored() {
    const s = notes[noteId], m = sent[noteId];
    const n = (m && (!s || !(s.at >= m.at)) ? m : s) || {};
    const text = typeof n.text === 'string' ? n.text : '';
    if (noteBox.value !== text) noteBox.value = text;
    verdict = typeof n.verdict === 'string' && VERDICTS.some((v) => v.id === n.verdict) ? n.verdict : '';
    pressVerdict();
    if (live) status();
  }
  // switch the box to the effect now playing, sending what was typed for the one before
  function openNote() {
    if (noteId === S.fx) return;
    flush();
    noteId = S.fx;
    const i = fxList.findIndex((e) => e.id === noteId), e = fxList[i];
    $('curName').textContent = e.name;
    $('view').closest('label').style.display = kinetic() ? 'none' : '';
    vbox.querySelector('[data-v="v1"]').hidden = kinetic();
    $('curPos').textContent = `${i + 1} of ${fxList.length}${kinetic() ? ' · ' + label() : hasV2(e) ? ' · V2' : ' · unchanged in V2'}`;
    $('noteFor').textContent = e.name;
    $('intent').textContent = IN.INTENT[noteId] || '';
    dirty = false;
    showStored();
  }
  function flush() {
    clearTimeout(timer);
    if (!dirty || !noteId || !db || !live) return;   // before the notes load, edits wait in the box
    dirty = false;
    const id = noteId, old = notes[id];
    const body = { effect: id, name: fxName(id), verdict, text: noteBox.value, at: Date.now(), seen: seenNow() };
    const same = old ? old.text === body.text && (old.verdict || '') === body.verdict : !body.text.trim() && !body.verdict;
    if (same && !unsent[id]) { status(); return; }
    send(id, body);
  }
  function send(id, body) {
    const ref = db.doc(`notes/${id}`);
    const empty = !body.text.trim() && !body.verdict;
    if (!sent[id] || sent[id].at <= body.at) sent[id] = body;
    const write = () => (empty ? ref.delete() : ref.set(body));
    if (noteId === id) status('Saving…');
    chain[id] = (chain[id] || Promise.resolve()).then(async () => {
      try { await write(); }
      catch (e) {
        if (e?.code !== 'unavailable') throw e;
        await sleep(400 + Math.random() * 1200); await write();   // a passing hitch: once more
      }
    }).then(() => {
      if (unsent[id] === body || (unsent[id] && unsent[id].at <= body.at)) delete unsent[id];
      status(dirty ? 'Not saved yet' : noteId === id ? (empty ? '' : `Saved ${when(body.at)}`) : undefined);
    }, (e) => {
      if (!unsent[id] || unsent[id].at <= body.at) unsent[id] = body;
      why = e?.code === 'quota_exceeded' ? 'the page has no room left for notes'
        : e?.code === 'invalid_argument' ? 'this view can only read notes' : 'the page cannot reach its notes right now';
      status();
    });
  }
  // dots on the effect buttons, the count, and the list of every note
  function marks() {
    for (const d of document.querySelectorAll('.dot[data-fx]')) {
      const n = notes[d.dataset.fx];
      const v = n ? (VERDICTS.some((x) => x.id === n.verdict) ? n.verdict : n.text ? 'note' : '') : '';
      if (v) d.dataset.v = v; else delete d.dataset.v;
      d.title = v === 'note' ? 'Has a note' : verdictName(v);
    }
    const k = fxList.filter((e) => notes[e.id]).length;
    $('progress').textContent = `${k} of ${fxList.length} effects have notes`;
    $('allTitle').textContent = k ? `Your notes, ${k} of ${fxList.length}` : 'Your notes';
    const list = $('list');
    list.replaceChildren();
    for (const e of fxList) {
      const n = notes[e.id]; if (!n) continue;
      const a = document.createElement('article');
      const h = document.createElement('h3');
      const go = document.createElement('button');
      go.type = 'button'; go.dataset.go = e.id; go.textContent = e.name;
      h.append(go);
      if (verdictName(n.verdict)) {
        const c = document.createElement('span');
        c.className = 'chip'; c.dataset.v = n.verdict; c.textContent = verdictName(n.verdict);
        h.append(c);
      }
      a.append(h);
      if (typeof n.text === 'string' && n.text.trim()) {
        const p = document.createElement('p'); p.className = 'txt'; p.textContent = n.text; a.append(p);
      }
      const w = document.createElement('p'); w.className = 'when';
      w.textContent = [typeof n.at === 'number' ? when(n.at) : '', typeof n.seen === 'string' ? n.seen : ''].filter(Boolean).join(' · ');
      a.append(w);
      list.append(a);
    }
    if (!list.children.length) {
      const p = document.createElement('p'); p.className = 'empty';
      p.textContent = live ? 'No notes yet. Step through the effects above and write what you see.'
        : storeOff ? 'Notes show here on the page at claude.ai, signed in.' : 'Your notes appear here once they load.';
      list.append(p);
    }
  }
  const smooth = matchMedia('(prefers-reduced-motion: reduce)').matches ? 'auto' : 'smooth';
  $('list').onclick = (e) => {
    const b = e.target.closest('button[data-go]'); if (!b) return;
    setFx(b.dataset.go);
    $('stage').scrollIntoView({ behavior: smooth, block: 'start' });
  };
  $('toAll').onclick = () => $('all').scrollIntoView({ behavior: smooth, block: 'start' });
  $('copyAll').onclick = async () => {
    const text = fxList.filter((e) => notes[e.id]).map((e) => {
      const n = notes[e.id], v = verdictName(n.verdict);
      return `${e.name}${v ? ` (${v})` : ''}\n${typeof n.text === 'string' && n.text.trim() ? n.text.trim() : ''}`.trim();
    }).join('\n\n');
    const cs = $('copyState');
    const say = (t) => { let s = cs.querySelector('span'); if (!s) { s = document.createElement('span'); cs.append(s); } s.textContent = t; };
    if (!text) { say('No notes to copy yet'); return; }
    try { await navigator.clipboard.writeText(text); say('Copied'); } catch (e) { say('Copying is blocked here: select the notes below instead'); }
  };

  // stepping through the effects: the buttons and the arrow keys
  function setFx(id) {
    if (!fxList.some((e) => e.id === id)) return;
    S.fx = id; pressFx();
    try { history.replaceState(null, '', '#' + id); } catch (err) { /* sandboxed */ }
    save(); openNote();
  }
  const step = (d) => { const i = fxList.findIndex((e) => e.id === S.fx); setFx(fxList[(i + d + fxList.length) % fxList.length].id); };
  $('prev').onclick = () => step(-1);
  $('next').onclick = () => step(1);
  addEventListener('keydown', (e) => {
    if (e.defaultPrevented || e.altKey || e.ctrlKey || e.metaKey || e.shiftKey) return;
    if (e.target.closest?.('textarea,input,select,[contenteditable]')) return;
    if (e.key === 'ArrowRight') { e.preventDefault(); step(1); }
    else if (e.key === 'ArrowLeft') { e.preventDefault(); step(-1); }
  });

  openNote();
  marks();
  // the page's database: a note per effect. The box opens once the stored notes have loaded, so a
  // note is never written over one the store holds but has not yet sent.
  (async () => {
    const off = (msg) => { clearTimeout(loadTimer); storeOff = true; noteBox.disabled = true; noteBox.placeholder = 'Notes cannot be saved here'; setState(msg, true); marks(); };
    for (let k = 0; k < 30 && !self.claude?.use; k++) await sleep(100);   // the host may still be setting up
    if (!self.claude?.use) { off('Notes are saved only on the page at claude.ai, signed in.'); return; }
    setState('Loading your notes…');
    loadTimer = setTimeout(() => { if (!live) setState('Your saved notes cannot be reached yet. The box opens once they load.', true); }, 10000);
    try { db = await self.claude.use('db'); } catch (e) { db = null; }
    if (!db) { off('Notes cannot be saved in this view. Open the page on claude.ai, signed in.'); return; }
    db.collection('notes').onSnapshot((snap) => {
      for (const ch of snap.docChanges()) {
        const id = ch.doc.id;
        if (ch.type === 'removed') { delete notes[id]; continue; }
        const d = ch.doc.data();
        if (!d || typeof d !== 'object') continue;
        notes[id] = d;
        if (unsent[id] && d.at >= unsent[id].at) delete unsent[id];   // the store has it, or newer
      }
      const first = !live && !snap.metadata.fromCache;
      if (!snap.metadata.fromCache) { live = true; clearTimeout(loadTimer); }
      if (first) {
        noteBox.disabled = false;
        noteBox.placeholder = 'What works, what does not, what to change';
        if (restored && restored.id === noteId && typeof restored.text === 'string') {
          noteBox.value = restored.text;
          verdict = VERDICTS.some((v) => v.id === restored.verdict) ? restored.verdict : '';
          pressVerdict(); dirty = true; restored = null; flush();
        }
        restored = null;
      }
      if (!dirty) showStored();
      marks();
    }, (e) => {
      live = false;
      off(e?.code === 'revoked' ? 'This view lost the page’s notes. Reload the page to write more.' : 'Your notes cannot be reached right now. Reload the page to try again.');
      marks();
    });
  })();

  // ---------- geometry: where each LED of a stick is drawn, and how much it faces the viewer
  let G = null;
  function layout() {
    const dpr = Math.min(2, devicePixelRatio || 1);
    const W = Math.round(cv.clientWidth * dpr), H = Math.round(cv.clientHeight * dpr);
    if (!W || !H) return;
    if (cv.width !== W || cv.height !== H) { cv.width = W; cv.height = H; }
    glow.width = Math.ceil(W / 4); glow.height = Math.ceil(H / 4);
    halo.width = Math.ceil(W / 12); halo.height = Math.ceil(H / 12);
    const st = STICKS[S.stick];
    const groups = viewMode() === 'both' ? 2 : 1;
    document.getElementById('stage').classList.toggle('solo', groups === 1);
    const top = 46 * dpr, bottom = 40 * dpr;
    const ppm = (H - top - bottom) / st.length;
    const R = (st.dia / 2) * ppm * 1.35;
    const wound = ((st.n - 1) / st.L) * PITCH[S.stick];
    const start = st.length - st.top - wound;
    const floorY = H - bottom;
    const xs = new Float32Array(st.n), ys = new Float32Array(st.n), fa = new Float32Array(st.n);
    for (let i = 0; i < st.n; i++) {
      const a = (2 * Math.PI * i) / st.L;
      xs[i] = -R * Math.sin(a); fa[i] = Math.cos(a);       // seen from the front, the strip climbs to the left
      ys[i] = floorY - (start + (i * wound) / (st.n - 1)) * ppm;
    }
    const centers = [];
    for (let g = 0; g < groups; g++) {
      const gw = W / groups, x0 = g * gw;
      const row = [];
      for (let k = 0; k < S.count; k++) row.push(x0 + gw * (k + 0.5) / S.count);
      centers.push(row);
    }
    G = { W, H, dpr, st, R, ppm, xs, ys, fa, floorY, centers, groups, led: Math.max(1.5, 5.5 * ppm), pitchPx: Math.max(1.2, PITCH[S.stick] * ppm * 0.8) };
  }
  new ResizeObserver(() => layout()).observe(cv);

  // ---------- V2 effects run a little lower on a stick with less supply per LED (fx2.js stickLevel)
  const level = (n) => Math.min(1, Math.sqrt(((n > 600 ? 3000 : 2600) - n - 120) / 20 / n / 0.158));

  // ---------- the firmware's output: gamma 2, current limit, 8 bits (dithered on long sticks)
  function pipeline(vals, n, supply, frameNo, bytes) {
    let sum = 0;
    for (let k = 0; k < n * 3; k++) { let v = vals[k]; v = v < 0 ? 0 : v > 1 ? 1 : v; sum += v * v; }
    const need = sum * 20 + n + 120;
    const limit = need <= supply ? 1 : (supply - n - 120) / (sum * 20);
    const long = n > 600, TH = [0.125, 0.625, 0.375, 0.875];
    for (let i = 0; i < n; i++) {
      const ph = Math.floor(((i * 2654435761) >>> 0) / 2 ** 30);
      for (let ch = 0; ch < 3; ch++) {
        let v = vals[i * 3 + ch]; v = v < 0 ? 0 : v > 1 ? 1 : v;
        const x = v * v * limit * 255;
        let b;
        if (x >= 255) b = 255;
        else if (!long) b = Math.floor(x + 0.5);
        else { const lo = Math.floor(x), fr = x - lo; b = lo >= 8 ? (fr > TH[(frameNo + ph + ch) & 3] ? lo + 1 : lo) : (fr >= 0.5 ? lo + 1 : lo); }
        bytes[i * 3 + ch] = b;
      }
    }
    return { need, limit };
  }

  // ---------- running
  let tEff = 0, tReal = 0, last = performance.now(), frameNo = 0;
  const vals = new Float32Array(1100 * 3), bytes = new Uint8Array(1100 * 3), out = [0, 0, 0];
  const meter = [{ need: 0, limit: 0, n: 0 }, { need: 0, limit: 0, n: 0 }];
  let meterAt = 0;
  const lin = new Float32Array(256);
  for (let b = 0; b < 256; b++) lin[b] = b / 255;
  const srgb = (x) => Math.round(255 * Math.pow(x > 1 ? 1 : x, 1 / 2.2));

  function beats() {
    const per = 60 / S.bpm, nb = Math.floor(tReal / per) + 1, ba = [], bl = [];
    for (let j = 0; j < 4; j++) {
      const b = nb - j;
      if (b < 1) { ba.push(99); bl.push(0); continue; }
      ba.push(tReal - (b - 1) * per);
      bl.push(0.55 + 0.45 * (((b * 2654435761) >>> 0) % 1000) / 1000);
    }
    const start = nb - ((nb - 1) & 7);
    const phrase = [0,1,2,3].map(i => 0.55 + 0.45 * ((((start + i) * 2654435761) >>> 0) % 1000) / 1000);
    return { bn: nb, ba, bl, phrase };
  }
  // the time of day the sticks get, in minutes after midnight; the Clock control can move it to just
  // before midnight, to watch New Year's countdown
  let clockOff = 0, clockMode = 'now', pickFrom = 720, pickAt = 0;
  function wallNow() {
    if (clockMode === 'pick' || clockMode === 'play') {
      const w = pickFrom + (performance.now() - pickAt) / 60000 * (clockMode === 'play' ? 900 : 1);
      return ((w % 1440) + 1440) % 1440;
    }
    const d = new Date(Date.now() + clockOff);
    return d.getHours() * 60 + d.getMinutes() + (d.getSeconds() + d.getMilliseconds() / 1000) / 60;
  }

  function frame(now) {
    requestAnimationFrame(frame);
    const dt = Math.min(0.1, (now - last) / 1000); last = now;
    if (S.playing) { tEff += dt * S.speed; tReal += dt; }
    if (!G) layout(); if (!G) return;
    if (G.st !== STICKS[S.stick] || G.groups !== (viewMode() === 'both' ? 2 : 1) || G.centers[0].length !== S.count) layout();
    frameNo++;
    const { W, H, st, xs, ys, fa, centers, led, pitchPx } = G;
    ctx.globalCompositeOperation = 'source-over';
    ctx.fillStyle = '#050506'; ctx.fillRect(0, 0, W, H);
    gctx.clearRect(0, 0, glow.width, glow.height); hctx.clearRect(0, 0, halo.width, halo.height);
    gctx.globalCompositeOperation = 'lighter'; hctx.globalCompositeOperation = 'lighter';
    const color = (COLORS.find((c) => c.id === S.color) || COLORS[0]).rgb;
    const b = beats(), wall = wallNow(), ld = ldFeed(wall);
    const sides = viewMode() === 'both' ? [M1, M2] : viewMode() === 'v1' ? [M1] : [M2];
    // poles
    for (const row of centers) for (const cx of row) {
      ctx.fillStyle = '#131317';
      ctx.fillRect(cx - G.R * 0.95, G.floorY - st.length * G.ppm, G.R * 1.9, st.length * G.ppm);
      ctx.fillStyle = '#1d1d23';
      ctx.fillRect(cx - G.R * 0.45, G.floorY - st.length * G.ppm, Math.max(1, G.R * 0.18), st.length * G.ppm);
    }
    ctx.fillStyle = '#16161b'; ctx.fillRect(0, G.floorY + 2, W, 1);
    ctx.globalCompositeOperation = 'lighter';
    sides.forEach((M, g) => {
      const fx = M.EFFECTS.find((e) => e.id === S.fx) || M.EFFECTS[0];
      const m = meter[viewMode() === 'v2' ? 1 : g];
      centers[g].forEach((cx, k) => {
        const c = { t: tEff, k, gx: S.count > 1 ? k / (S.count - 1) : 0.5, gn: S.count, color, reduced: false, bn: b.bn, phrase: b.phrase, ba: b.ba, bl: b.bl, wall, lpt: st.L, ...ld };
        for (let i = 0; i < st.n; i++) {
          out[0] = out[1] = out[2] = 0;
          fx.fn((i + 0.5) / st.n, i, st.n, c, out);
          vals[i * 3] = out[0]; vals[i * 3 + 1] = out[1]; vals[i * 3 + 2] = out[2];
        }
        if (fx.v2) { const lv = level(st.n); for (let k = 0; k < st.n * 3; k++) vals[k] *= lv; }
        const r = pipeline(vals, st.n, st.supply, frameNo, bytes);
        m.need += r.need; m.limit += r.limit; m.n++;
        for (let i = 0; i < st.n; i++) {
          const f = fa[i];
          if (f < 0.03) continue;
          const j = i * 3, R0 = lin[bytes[j]], G0 = lin[bytes[j + 1]], B0 = lin[bytes[j + 2]];
          if (R0 + G0 + B0 === 0) continue;
          const e = Math.pow(f, 0.7);
          const x = cx + xs[i], y = ys[i];
          const w = led * (0.3 + 0.7 * f);
          ctx.fillStyle = `rgb(${srgb(R0 * e * 1.7)},${srgb(G0 * e * 1.7)},${srgb(B0 * e * 1.7)})`;
          ctx.fillRect(x - w / 2, y - pitchPx / 2, w, pitchPx);
          const gs = `rgb(${srgb(R0 * e * 0.9)},${srgb(G0 * e * 0.9)},${srgb(B0 * e * 0.9)})`;
          gctx.fillStyle = gs; gctx.fillRect(x / 4 - 0.6, y / 4 - 0.6, 1.2, 1.2);
          hctx.fillStyle = gs; hctx.fillRect(x / 12 - 0.5, y / 12 - 0.5, 1, 1);
        }
      });
    });
    ctx.imageSmoothingEnabled = true;
    ctx.globalAlpha = 0.9; ctx.drawImage(glow, 0, 0, W, H);
    ctx.globalAlpha = 0.75; ctx.drawImage(halo, 0, 0, W, H);
    ctx.globalAlpha = 1;
    if (now - meterAt > 400) {
      meterAt = now;
      const fx2 = fxList.find((e) => e.id === S.fx);
      $('l1').textContent = kinetic() ? label() : S.view === 'v2' ? (hasV2(fx2) ? 'V2' : 'V2 (unchanged)') : 'Now (V1)';
      $('l2').textContent = hasV2(fx2) ? 'V2' : 'V2 (unchanged)';
      const ids = viewMode() === 'both' ? [0, 1] : [viewMode() === 'v2' ? 1 : 0];
      ids.forEach((q, slot) => {
        const mm = meter[q];
        if (!mm.n) return;
        const need = mm.need / mm.n / 1000, lim = mm.limit / mm.n;
        const supply = st.supply / 1000;
        $(slot ? 'p2' : 'p1').textContent = lim > 0.995 ? `asks ${need.toFixed(1)} A of ${supply.toFixed(1)} A, full brightness`
          : `asks ${need.toFixed(1)} A of ${supply.toFixed(1)} A, turned down to ${Math.round(lim * 100)} %`;
        mm.need = mm.limit = mm.n = 0;
      });
    }
  }
  layout();
  requestAnimationFrame(frame);
}
