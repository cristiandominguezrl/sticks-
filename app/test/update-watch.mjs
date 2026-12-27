// Simulated WebSocket and firmware endpoints only. No network or real timers for installs.
import assert from 'node:assert/strict';
import {setTimeout as delay} from 'node:timers/promises';
import {watchUpdates, firmwareOffer} from '../web/js/update-watch.js';

const win = new EventTarget(), doc = new EventTarget();
globalThis.window = Object.assign(win, {matchMedia:() => ({matches:false})});
globalThis.document = Object.assign(doc, {hidden:false,documentElement:{dataset:{build:'dev'}}});
globalThis.location = {host:'sticks.local',protocol:'http:'};
const prefs = new Map();
globalThis.localStorage = {getItem:k=>prefs.get(k),setItem:(k,v)=>prefs.set(k,v)};
const timers = {setTimeout,setInterval};
for (const [key,fn] of Object.entries(timers)) globalThis[key] = (...args) => fn(...args).unref();
let socket;
globalThis.WebSocket = class {
  constructor() { socket=this; this.readyState=1; }
  send() {}
  close() { this.readyState=3; }
};
const post = m => socket.onmessage({data:JSON.stringify(m)});
const latest='0.9.40';
const sticks = ['a','b','c','d','e','f'].map((id,i)=>({
  id,ip:id+'.local',name:'Stick '+id,online:i!==1,group:i?'b':'a',slot:i+1,
  fw:i===0?latest:i===1?'0.9.39-preview':'0.9.32'
}));
function hello(id) {
  socket.onopen();
  post({t:'hello', system:{self:id,api:2,ownPower:true,group:{id},groups:[{id:'a'},{id:'b'}],
    sticks, scene:{on:true,effect:'confetti'},network:{ssid:'Studio'}}});
}
const calls=[], installs=[];
let checked=false;
globalThis.fetch=async(path,opts={})=>{
  const url=new URL(path,'http://sticks.local');
  const st=sticks.find(s => s.ip===url.hostname || s.id==='a' && url.hostname==='sticks.local');
  const reply=v=>({ok:true,json:async()=>v});
  if (!st) return {ok:false};
  if (url.pathname==='/api/system') return st.id==='d'?{ok:false}:reply({self:st.id,show:{songs:[{}],stored:false}});
  assert.equal(url.pathname,'/api/update');
  const action=opts.body?JSON.parse(opts.body).action:'read';
  calls.push([st.id,action,url.hostname]);
  if(action==='install') {installs.push(st.id);return {ok:false};}
  if(action==='check') {checked=true;return reply({ok:true});}
  return reply({fw:st.fw,channel:st.id==='e'?'beta':'stable',sigCheck:st.id!=='f',state:'idle',
    latest:{version:st.id==='e'?'0.10.0':latest},checked:st.id!=='c'||checked,
    ...(['c','d'].includes(st.id)?{}:{songs:23,songsStored:true})});
};
const store=await import('../web/js/store.js');
let checks=0, returns=0;
store.on(event=>{if(event==='fw' && !store.S.fw.checking)checks++;});
watchUpdates(store,()=>returns++);
async function completed(n) {
  const deadline=Date.now()+7000;
  while (checks<n && Date.now()<deadline) await delay(25);
  assert.equal(checks,n);
}
store.start();
hello('a');
await completed(1);
assert.equal(firmwareOffer(store),null);
assert.equal(checked,true);
assert.deepEqual(store.songsHeld().map(s=>s.id),['c']);
assert.deepEqual(store.S.fw.unverified,['d']);
assert.equal(store.S.fw.latest.version,latest);
assert.ok(!calls.some(([id])=>id==='b'));
assert.deepEqual(installs,[]);
sticks[1].online=true;
post({t:'stick',id:'b',patch:{online:true}});
for(let i=0;i<10;i++)store.emit('groups');
await completed(2);
const offer=firmwareOffer(store);
assert.deepEqual(offer.targets.map(st=>st.id),['b']);
assert.equal(offer.version,latest);
assert.deepEqual(installs,[]);
post({t:'stick',id:'b',patch:{online:false}});
assert.equal(firmwareOffer(store),null);
post({t:'stick',id:'b',patch:{online:true}});
await completed(3);
assert.equal(firmwareOffer(store).key,offer.key);
calls.length=0;
store.pickGroup('b');
hello('b');
await completed(4);
assert.ok(calls.some(([id,,host])=>id==='b' && host==='b.local'));
assert.ok(!calls.some(([,,host])=>host==='sticks.local'));
doc.hidden=true;
doc.dispatchEvent(new Event('visibilitychange'));
sticks[1].fw=latest;
doc.hidden=false;
doc.dispatchEvent(new Event('visibilitychange'));
await completed(5);
assert.equal(returns,1);
assert.equal(firmwareOffer(store),null);
assert.deepEqual(installs,[]);
console.log('PASS · app open, rejoin, group switch, foreground, stable channel, song protection and zero installs.');
