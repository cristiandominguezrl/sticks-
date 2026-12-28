// Node 22+ · isolated fixtures, no network or physical controller.
// In-memory fixtures only. No network, controller or file upload.
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
import assert from 'node:assert/strict';
import {setTimeout as wait} from 'node:timers/promises';

const noop = () => {};
const packets = [], requests = [], unexpected = [];
const prefs = new Map();
let socket;
globalThis.document = {addEventListener:noop, documentElement:{dataset:{build:'dev'}}};
globalThis.window = {addEventListener:noop, matchMedia:() => ({matches:false})};
globalThis.location = {host:'localhost', protocol:'http:'};
globalThis.localStorage = {
  getItem:key => prefs.get(key) ?? null,
  setItem:(key,value) => prefs.set(key,value)
};
globalThis.WebSocket = class {
  constructor() { socket = this; this.readyState = 1; }
  send(payload) { packets.push(JSON.parse(payload)); }
  close() { this.readyState = 3; this.onclose?.(); }
};
globalThis.XMLHttpRequest = class {
  constructor() { throw new Error('File uploads are outside this probe'); }
};
// The ongoing connection watchdog and retry timers must not keep this CLI alive.
for (const name of ['setTimeout','setInterval']) {
  const timer = globalThis[name];
  globalThis[name] = (...args) => timer(...args).unref();
}
const current='0.9.39-preview', previous='0.9.32';
const devices = ['a','b','c','d'].map((id,k) => ({
  id, name:id, group:k<3 ? 'main' : 'home', slot:k<3 ? k+1 : 1, fw:previous,
  leds:597, online:true, ip:id+'.local', own:{}
}));
const status = new Map();
globalThis.fetch = async (path, opts = {}) => {
  // All responses, including update and feed responses, originate here.
  const url = new URL(path,'http://localhost');
  if (url.pathname === '/firmware/stable.json') return {ok:true,json:async()=>null};
  const st = devices.find(s => (s.id==='a'?'localhost':s.ip)===url.hostname);
  if (url.pathname !== '/api/update' || !st) {
    unexpected.push(path);
    return {ok:false};
  }
  if (opts.method === 'POST') {
    const action = JSON.parse(opts.body).action;
    if (action !== 'install') { unexpected.push(action); return {ok:false}; }
    requests.push(st.id);
    status.set(st.id,'installing');
    // Model unloading the first page after the controller received an install
    // request. Its continuation never runs again. Only the fresh store polls.
    if (requests.length===1) return new Promise(() => {});
    st.fw=current;
    status.delete(st.id);
    return {ok:true,json:async()=>({ok:true})};
  }
  return {ok:true,json:async()=>({
    fw:st.fw,channel:'stable',checked:true,latest:{version:current},
    songs:23,songsStored:true,state:status.get(st.id) || 'idle'
  })};
};
const page = async label => {
  const store=await import('../web/js/store.js?probe='+label);
  store.start();
  socket.onopen();
  socket.onmessage({data:JSON.stringify({t:'hello',system:{
    self:'a',api:2,ownPower:true,group:{id:'main'},sticks:devices,
    network:{ssid:'Lab',saved:['Lab']},
    scene:{effect:'confetti',color:'auto',speed:1,brightness:.4,sync:true,audio:false,on:true}
  }})});
  assert.ok(store.connected());
  return store;
};
const ids = list => list.map(s=>s.id);
const poll = async fn => {
  const deadline=Date.now()+7000;
  while (!fn() && Date.now()<deadline) await wait(30);
  assert.ok(fn());
};
const app=readFileSync(new URL('../web/js/app.js',import.meta.url),'utf8');
function logic(store) {
  // Use the same pure renderers and draft helper functions as the phone.
  const from=(start,end)=>app.slice(app.indexOf(start),app.indexOf(end,app.indexOf(start)+1));
  const mock={store,S:store.S,esc:String,count:n=>n+' sticks',list:n=>n.join(', '),$:(key)=>fields[key],
    fwChecking:false,groupLabel:null,fwLatest:()=>store.S.fw.latest,fw:()=>store.S.fw,
    fwReady:()=>store.behindLatest().length>0,fwCan:()=>true,fwTodo:store.behindLatest,fwRolled:()=>[],fwDay:()=>''};
  const fields={'#wf-ssid':{value:'Draft name'},'#wf-pass':{value:'mock'}};
  const src=from("const isLinked =","function reviewTargets(")+
    from("const otaOrder =", "function renderFirmware()")+
    from("function noteHTML(", "function renderManageSticks()")+
    from("const wf = {", "function wfSave(")+
    '({scopeHTML,scopeKey,progressHTML,updateHTML,wf,wfDraft,wfRemember,fields:$(\'#wf-ssid\')})';
  return runInNewContext(src,mock);
}
const first=await page('initial');
const firstUI=logic(first);
firstUI.wf.typed=true;
firstUI.wfRemember();
firstUI.wf.typed=false;
firstUI.wf.ssid='Different';
assert.equal(firstUI.wfDraft(),undefined);
firstUI.wf.typed=true;
assert.equal(firstUI.wfDraft().name,'Draft name');
assert.equal(firstUI.wfDraft().pass,'mock');
assert.match(app,/class="[^"]*btn--ghost" type="button" data-act="sheet-close">Cancel/);
assert.match(app,/dataset\.act = 'wf-back'/);
assert.doesNotMatch(app,/data-act="wf-back">Back<\/button>/);
assert.match(firstUI.scopeHTML(first.S.sticks,first.online()),/3 sticks/);
assert.match(firstUI.scopeHTML(first.everyStick(),first.everyOnline()),/4 sticks in 2 groups/);
assert.notEqual(firstUI.scopeKey(first.S.sticks,first.online()),firstUI.scopeKey(first.everyStick(),first.everyOnline()));
const ack=(seq,t='ack')=>socket.onmessage({data:JSON.stringify({t,seq})});
const restarting=first.restartAll();
assert.deepEqual([packets.at(-1).t,packets.at(-1).id,packets.at(-1).group],['restart','all','main']);
ack(packets.at(-1).seq);
assert.equal(await restarting,true);
const saving=first.wifiSave('Example','demo draft',false);
let settled=false;
saving.then(()=>{settled=true;});
const packet=packets.at(-1);
assert.equal(packet.pass,'demo draft');
ack(packet.seq+1);
await wait(10);
assert.equal(settled,false);
ack(packet.seq);
assert.equal(await saving,true);
const declined=first.wifiForget('Example');
ack(packets.at(-1).seq,'nack');
assert.equal(await declined,false);
console.log('PASS · Wi-Fi drafts, grouped targets, matching ack, wrong sequence and rejection');
await first.checkUpdates();
assert.equal(first.behindLatest().length,4);
first.updateAll();
assert.deepEqual(requests,['b']);
const pending=first.setNetName('Sticks! Example','mock');
socket.close();
assert.equal(await pending,false);
const sent=packets.length;
assert.equal(await first.wifiSave('Other',null,true),false);
assert.equal(packets.length,sent);
assert.match(firstUI.updateHTML(),/Updating/);
console.log('PASS · disconnect before save and between send and acknowledgement');
const fresh=await page('after-reload');
await fresh.checkUpdates();
assert.equal(fresh.S.ota.current,'b');
assert.deepEqual(fresh.S.ota.queue,['c','d','a']);
devices[1].fw=current;
status.clear();
await poll(()=>fresh.S.ota.stage==='waiting');
assert.deepEqual(fresh.S.ota.done,['b']);
assert.deepEqual(fresh.resumable(),['c','d','a']);
assert.match(logic(fresh).updateHTML(),/1 complete · 3 waiting/);
assert.deepEqual(requests,['b']);
console.log('PASS · reload during install recovers the active device and three waiting, no duplicate install');
devices[3].online=false;
const offline=await page('offline');
await offline.checkUpdates();
assert.deepEqual(offline.resumable(),['c','a']);
assert.match(logic(offline).updateHTML(),/1 offline/);
offline.resumeBatch();
await poll(()=>offline.S.ota.stage==='waiting' && !offline.S.fw.checking);
assert.deepEqual(offline.S.ota.done,['b','c','a']);
assert.deepEqual(offline.S.ota.queue,['d']);
assert.deepEqual(requests,['b','c','a']);
assert.deepEqual(offline.resumable(),[]);
devices[3].online=true;
const back=await page('back');
await back.checkUpdates();
assert.deepEqual(back.resumable(),['d']);
back.resumeBatch();
await poll(()=>back.S.ota.stage==='finished' && !back.S.fw.checking);
assert.equal(back.pendingUpdate(),false);
assert.equal(back.S.ota.done.length,4);
assert.deepEqual(requests,['b','c','a','d']);
console.log('PASS · explicit resume, offline member retained, last device reconnects and completes');
devices[3].fw=previous;
devices[3].online=false;
const last=await page('final');
await last.checkUpdates();
assert.match(logic(last).updateHTML(),/offline/);
assert.doesNotMatch(logic(last).updateHTML(),/Up to date/);
assert.deepEqual(unexpected,[]);
console.log('PASS · offline older stick prevents an all-current claim');
