import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {previousPreferences, previousAudio,
        readLivePreference, recordingDatabase} from '../web/js/live-storage.js';
const source = readFileSync(new URL('../web/js/live.js',import.meta.url),'utf8');
const values = {delay:'0', fade:'6000', songs:JSON.stringify({order:['b','a'],out:['c'],lights:['a']})};
const pads = 'sticks.live.sixPads';
const entries = new Map([[pads,'["comet","storm"]']]);
const storage = {getItem:k=>entries.get(k)??null, setItem:(k,v)=>entries.set(k,v)};
for (const [field, value] of Object.entries(values)) {
  const key = 'sticks.live.'+field, previous = previousPreferences[field];
  assert.ok(source.includes("'"+key+"'"));
  assert.ok(previous && previous !== key);
  assert.equal(readLivePreference(key,storage),null);
  entries.set(previous,value);
  assert.equal(readLivePreference(key,{...storage,setItem(){throw Error('full')}}),value);
  assert.equal(readLivePreference(key,storage),value);
  assert.equal(entries.get(key),value);
  assert.equal(entries.get(previous),value);
  entries.set(key,'new value');
  assert.equal(readLivePreference(key,storage),'new value');
}
assert.equal(entries.get(pads),'["comet","storm"]');
assert.equal(readLivePreference('sticks.live.fade',{getItem(){throw Error('denied')}}),null);

// Simulate IndexedDB with and without database enumeration. Verify that a
// missing DB is never created by a probe and only metadata is accessed.
const current='sticks-live';
assert.ok(source.includes("'"+current+"'"));
for (const enumerate of [true,false]) {
  for (const [oldCount,newCount,expected] of [
    [null,null,current],[0,null,current],[2,null,previousAudio],[2,1,current],[null,1,current]
  ]) {
    const libraries = new Map([[previousAudio,oldCount],[current,newCount]].filter(([,v])=>v!==null));
    let opened=0, closed=0;
    const factory = {
      open(name) {
        const req = {};
        queueMicrotask(()=>{
          if (!libraries.has(name)) {
            req.transaction = {abort(){queueMicrotask(()=>req.onerror());}};
            req.onupgradeneeded({oldVersion:0});
            return;
          }
          opened++;
          req.result = {
            close(){closed++;},
            transaction(table,mode) {
              assert.equal(table,'meta'); assert.equal(mode,'readonly');
              return {objectStore(store) {
                assert.equal(store,'meta');
                return {count(){
                  const count={result:libraries.get(name)};
                  queueMicrotask(()=>count.onsuccess());
                  return count;
                }};
              }};
            }
          };
          req.onsuccess();
        });
        return req;
      }
    };
    if (enumerate) factory.databases=async()=>[...libraries.keys()].map(name=>({name}));
    assert.equal(await recordingDatabase(factory,current),expected);
    assert.equal(opened,closed);
  }
}
console.log('Upgrade checks passed for delay, fades, song order, exclusions, lights-only choices, pads and 10 audio library states.');
