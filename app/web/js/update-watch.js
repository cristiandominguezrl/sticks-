// Start with a fresh roster, then coalesce the bursts of joins that follow a restart.
// Never infer that somebody approved an install from a rejoin or a saved plan.
export function watchUpdates(store, onReturn) {
  const {S} = store;
  let roster = '', timer, due = false, settled = false;
  const ready = () => !document.hidden && S.mode !== 'setup' && store.firmwareLinked() &&
    store.everyOnline().length && !store.updating() && S.ota?.stage !== 'picked';
  function schedule(delay) {
    clearTimeout(timer);
    timer = setTimeout(() => {
      if (!ready() || S.fw.checking) return;
      due = false;
      store.checkUpdates();
    }, delay);
  }
  function refresh() {
    due = true;
    if (ready()) schedule(500);
  }
  store.on(what => {
    if (what === 'fw') {
      if (S.fw.checking) { clearTimeout(timer); due = false; return; }
      if (!ready()) return;
      // Allow a just-booted stick to finish its first internet check. After
      // that, back off when offline. A roster change always checks sooner.
      const retry = S.fw.error || S.fw.unverified?.length || S.fw.pending;
      schedule(due ? 500 : retry ? (settled ? 120000 : 12000) : 15*60000);
      settled = true;
      return;
    }
    if (!['open','sticks','groups','net','ota'].includes(what)) return;
    if (!ready()) { clearTimeout(timer); roster = ''; return; }
    const key = JSON.stringify([S.self, S.net.away, store.everyOnline().map(st => [st.id,st.ip]).sort()]);
    if (roster !== key) { roster = key; settled = false; refresh(); }
  });
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) clearTimeout(timer);
    else { onReturn(); refresh(); }
  });
  window.addEventListener('online', refresh);
  window.addEventListener('pageshow', e => { if (e.persisted) { onReturn(); refresh(); } });
}

// Later lasts for this visit. A different version or another eligible stick
// should still get a prompt, including one in a different group.
export function firmwareOffer(store) {
  const {S} = store;
  const resume = S.ota?.stage === 'waiting';
  if (!store.firmwareLinked() || !S.fw.latest || !S.fw.source || store.updating() ||
      (S.ota && !resume && S.ota.stage !== 'finished')) return null;
  const targets = resume ? store.resumable().map(store.anyById) : store.behindLatest();
  if (!targets.length || (resume && S.ota.name)) return null;
  const version = S.fw.latest.version;
  return { version, resume, targets,
    key: JSON.stringify([S.fw.channel, version, resume, targets.map(st => st.id).sort()]) };
}
