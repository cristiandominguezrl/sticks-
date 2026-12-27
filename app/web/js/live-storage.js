// Preserve existing preferences and audio on the same web origin.
export const previousPreferences = {
  delay: 'sticks.parade.delay',
  songs: 'sticks.bike.queue',
  fade: 'sticks.bike.fade'
};

// Copy each value only on first use. Leave the source intact for older firmware
// and fall back to it when the browser has no space for the new key.
export function readLivePreference(key, storage) {
  try {
    storage ??= globalThis.localStorage;
    const value = storage.getItem(key);
    if (value !== null) return value;
    const field = key.startsWith('sticks.live.') && key.slice('sticks.live.'.length);
    const oldKey = Object.prototype.hasOwnProperty.call(previousPreferences, field) && previousPreferences[field];
    if (!oldKey) return null;
    const saved = storage.getItem(oldKey);
    if (saved !== null) {
      try { storage.setItem(key, saved); } catch { /* still readable */ }
    }
    return saved;
  } catch { return null; }
}

// IndexedDB has no rename operation. Reuse a populated library in place, so
// old downloads don't consume double the space or reappear after removal.
// A clean installation and an empty legacy library both use the new name.
export const previousAudio = 'sticks-bike';
function hasLibrary(factory, name, requireSongs) {
  return new Promise((resolve, reject) => {
    const req = factory.open(name);
    let absent = false;
    req.onupgradeneeded = event => {
      if (event.oldVersion === 0) {
        absent = true;
        req.transaction.abort();
      }
    };
    req.onerror = () => absent ? resolve(false) : reject(req.error);
    req.onblocked = () => reject(new Error('Library busy'));
    req.onsuccess = () => {
      const db = req.result;
      try {
        if (!requireSongs) { resolve(true); return; }
        const count = db.transaction('meta', 'readonly').objectStore('meta').count();
        count.onsuccess = () => resolve(count.result > 0);
        count.onerror = () => reject(count.error);
      } catch (error) { reject(error); }
      finally { db.close(); }
    };
  });
}

export async function recordingDatabase(factory, current) {
  if (!factory) throw new Error('No IndexedDB');
  let list;
  try { list = await factory.databases?.(); } catch { /* use non-creating probes */ }
  if (list) {
    if (list.some(db => db.name === current) || !list.some(db => db.name === previousAudio)) return current;
  } else if (await hasLibrary(factory, current, false)) return current;
  return await hasLibrary(factory, previousAudio, true) ? previousAudio : current;
}
