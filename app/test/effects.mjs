// Node 22+ · isolated fixtures, no network or physical controller.
// Browser-independent tests using the actual store, the preview renderer,
// and extracted UI helpers. No local server.
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
import {setTimeout as wait} from 'node:timers/promises';
import assert from 'node:assert/strict';

const noop = () => {};
const sent = [];
let socket;
globalThis.document = {addEventListener:noop, documentElement:{dataset:{build:'dev'}}};
globalThis.window = {addEventListener:noop, matchMedia:()=>({matches:false})};
const prefs=new Map();
globalThis.localStorage={getItem:k=>prefs.get(k)||null,setItem:(k,v)=>prefs.set(k,v)};
globalThis.location = {host:'test.invalid', protocol:'http:'};
globalThis.fetch = () => {throw Error('Network calls are disabled')};
globalThis.WebSocket = class {
  constructor(){socket=this; this.readyState=1}
  send(json){sent.push(JSON.parse(json))}
  close(){}
};
for(const key of ['setTimeout','setInterval']) {
  const timer = globalThis[key];
  globalThis[key] = (...args) => timer(...args).unref();
}
const store = await import('../web/js/store.js');
const {S} = store;
const read = path => readFileSync(new URL('../'+path,import.meta.url),'utf8');
const app = read('web/js/app.js');
function part(src,begin,end) {
  const start=src.indexOf(begin), stop=src.indexOf(end,start+1);
  assert.ok(start>=0 && stop>start,'Refresh test boundaries for '+begin);
  return src.slice(start,stop);
}
const preview = {hidden:true}, screen = {scrollTop:240};
let staleInput=0;
const ui = runInNewContext([
  part(app,'function guardGesture(','// colour swatches'),
  part(app,'let syncOpenedPreview','function leaveMusic('),
  '({guardGesture,syncCheck,stopSyncCheck})'
].join('\n'),{S,store,preview,document:{addEventListener:noop},$:selector=>{assert.equal(selector,'#s-effects');return screen},showPreview:visible=>{preview.hidden=!visible},renderEffects:()=>{staleInput++}});
const base = {effect:'rainbow',color:'auto',speed:1,brightness:.4,sync:false,audio:false,on:true,rev:1,audioSource:'b'};
const roster = (ids='abc',group='main') => Array.from(ids,(id,i)=>({
  id,name:'Stick '+id.toUpperCase(),slot:i+1,group,own:{},online:true,leds:597,fw:'test'
}));
store.start();
const receive = m => socket.onmessage({data:JSON.stringify(m)});
function reset(ids='abc',group='main') {
  prefs.clear();
  socket.readyState=1;
  receive({t:'hello',system:{api:2,self:ids[0],ownPower:true,scene:base,sticks:roster(ids,group),group:{id:group,name:group==='main'?'Show':'Home'}}});
  store.targetAll();
  sent.length=0;
}
const receiveStick=(id,online)=>receive({t:'stick',id,patch:{online},why:online?'joined':'lost'});
const idsLit=()=>S.sticks.filter(st=>!store.isOff(st)).map(st=>st.id).sort();
const settings=()=>JSON.stringify([
  S.groupId, S.group, S.allOff, S.sync, S.audio, S.audioSource,
  S.sticks.map(st=>[st.id,st.own]), [...S.target]
]);

reset();
store.targetOnly('a');
const input={handlers:{},addEventListener(k,fn){this.handlers[k]=fn}};
ui.guardGesture(input);
input.handlers.pointerdown({});
store.setSetting('brightness',.25);
store.setSetting('brightness',.26);
const n=sent.length;
receiveStick('a',false);
assert.deepEqual([...S.target],['a']);
assert.deepEqual(store.missingTargets(),['Stick A']);
assert.equal(store.canEditLights(),false);
store.setSetting('effect','confetti');
store.setGlobal('sync',true);
store.setAllOff(true);
store.setSticksOn(['b'],false);
store.makeAllMatch();
store.everyGroupBrightness(.51);
await wait(90);
assert.equal(sent.length,n,'Late packets after selection loss');
assert.ok(sent.every(m=>m.target.length===1 && m.target[0]==='a'));
receiveStick('a',true);
assert.equal(store.canEditLights(),true);
const event={stopped:false,stopImmediatePropagation(){this.stopped=true}};
input.handlers.input(event);
assert.equal(event.stopped,true,'Interrupted drag resumed after reconnect');
assert.equal(staleInput,1);
input.handlers.pointerdown({});
event.stopped=false;
input.handlers.input(event);
assert.equal(event.stopped,false);
receive({t:'sticks',sticks:roster('bc')});
store.setSetting('effect','aurora');
assert.equal(sent.length,n);
assert.deepEqual(store.missingTargets(),['Stick A']);
store.toggleTarget('b');
store.setSetting('effect','aurora');
assert.deepEqual(sent.at(-1).target,['b']);
store.targetAll();
store.setSetting('effect','confetti');
assert.equal(sent.at(-1).target,'all');
reset();
store.targetOnly('b');
store.toggleTarget('a');
receiveStick('a',false);
store.setSetting('effect','confetti');
assert.equal(sent.length,0,'Partial selection cannot silently narrow or grow');
socket.readyState=3;
store.targetAll();
const offline=settings();
store.setSetting('effect','confetti');
store.setAllOff(true);
assert.equal(settings(),offline);
reset();
store.targetOnly('a');
receive({t:'sticks',sticks:roster('def','home'),group:{id:'home',name:'Home'}});
store.setSetting('effect','confetti');
assert.equal(sent.length,0,'Automatic group failover cannot reset an explicit selection');
assert.deepEqual(store.missingTargets(),['Stick A']);
reset();
store.targetOnly('a');
receive({t:'sticks',sticks:[...roster(),...roster('def','home').map(st=>({...st,ip:'127.0.0.1'}))]});
store.pickGroup('home');
store.setSetting('effect','confetti');
assert.equal(sent.length,0,'An open socket must wait for the new roster');
receive({t:'hello',system:{api:2,self:'d',ownPower:true,scene:base,sticks:roster('def','home'),group:{id:'home',name:'Home'}}});
assert.equal(S.target.size,0);
store.setSetting('effect','confetti');
assert.equal(sent.at(-1).group,'home');
console.log('PASS · Loss during a drag, reconnect, removed ID, partial selection, deliberate retargeting, failover and offline guard');

reset();
store.setSticksOn(['c'],false);
store.targetOnly('a');
store.setSetting('effect','aurora');
store.setSetting('speed',.32);
store.setSetting('color','#00ffff');
store.setSetting('brightness',.9);
await wait(65);
sent.length=0;
const before=settings();
ui.syncCheck();
assert.equal(screen.scrollTop,0);
assert.equal(preview.hidden,false);
assert.equal(S.syncTest,true);
store.setSetting('effect','confetti');
store.setAllOff(true);
for (let i=0;i<12;i++) store.step(.05);
assert.ok(Math.max(...S.sticks[2].col)>.1,'Dark stick must visibly join sync test');
assert.deepEqual(S.sticks[0].col,S.sticks[1].col);
assert.deepEqual(S.sticks[1].col,S.sticks[2].col);
ui.syncCheck();
assert.equal(S.syncTest,false);
assert.equal(preview.hidden,true);
assert.equal(settings(),before);
assert.deepEqual(sent.map(m=>[m.t,m.on,m.group]),[['sync-check',true,'main'],['sync-check',false,'main']]);
assert.deepEqual(idsLit(),['a','b']);
store.step(.05);
assert.equal(Math.max(...S.sticks[2].col),0);
preview.hidden=false;
ui.syncCheck();
ui.stopSyncCheck();
assert.equal(preview.hidden,false);
assert.equal(settings(),before);
console.log('PASS · Sync comet visible on all sticks and restores hidden and shown preview, overrides, power, sync, selection');

// The controller still broadcasts live settings and per-stick overrides.
reset();
store.targetOnly('b');
receive({t:'scene',scene:{...base,effect:'candle',on:false,audio:true}});
assert.deepEqual(idsLit(),[]);
assert.equal(S.group.effect,'candle');
assert.equal(S.audio,true);
assert.equal(S.audioSource,'b');
const reordered=roster('cab');
reordered.find(st=>st.id==='b').own={on:true,effect:'aurora'};
receive({t:'sticks',sticks:reordered});
assert.deepEqual(idsLit(),['b']);
assert.deepEqual([...S.target],['b']);
assert.equal(store.readSetting('effect').value,'aurora');
receive({t:'scene',scene:base,clear:['effect']});
assert.deepEqual(idsLit(),['a','b','c']);
assert.equal(store.readSetting('effect').value,'rainbow');
assert.equal(sent.length,0);
console.log('PASS · Controller settings, power and per-stick overrides survive roster reordering');
