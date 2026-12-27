// Run on Node 22 with an isolated loopback mock. No addresses supplied by the operator.
import {spawn} from 'node:child_process';
import {once} from 'node:events';
import {fileURLToPath} from 'node:url';
import {setTimeout as delay} from 'node:timers/promises';
import assert from 'node:assert/strict';
import {EFFECTS,SHOW_EFFECTS,LIVE_EFFECT} from '../web/js/effects.js';
const port = 18981;
const mock = spawn(process.execPath,[fileURLToPath(new URL('../mock/server.mjs',import.meta.url)), '--port',String(port),'--sticks','9','--missing','0','--slow','0','--group2','4,5,6,7','--group3','8,9','--big','8,9','--group-names','Show,Tree,Home'],{stdio:['ignore','pipe','inherit']});
const group = async (id='') => {
  const data = await (await fetch('http://127.0.0.1:'+port+'/api/system?s='+id)).json();
  assert.equal(data.mock,true);
  return data;
};
let seq=0;
const sockets=[];
async function connect(self) {
  const ws = new WebSocket('ws://127.0.0.1:'+port+'/ws?c=check&s='+self);
  sockets.push(ws);
  await once(ws,'open');
  return (packet,expected='ack')=>new Promise((resolve,reject)=>{
    const tag=++seq;
    const timer=setTimeout(()=>reject(Error('No response to '+tag)),3000);
    ws.onmessage = e=>{
      const m=JSON.parse(e.data);
      if(m.seq===tag && ['ack','nack'].includes(m.t)){
        clearTimeout(timer);
        if(m.t!==expected)reject(Error('Unexpected '+m.t+' for '+tag));
        else resolve();
      }
    };
    ws.send(JSON.stringify({...packet,seq:tag}));
  });
}
try {
  await Promise.race([once(mock.stdout,'data'),once(mock,'exit').then(()=>{throw Error('mock startup failed')})]);
  for(let k=0;k<50;k++){ if((await group()).sticks.every(s=>s.online))break; await delay(100); }
  const base=await group();
  const selected=[1,4,8].map(k=>base.sticks.find(s=>s.slot===k).id);
  const snapshots=()=>Promise.all(selected.map(group));
  const views=await snapshots();
  assert.deepEqual(views.map(v=>v.sticks.filter(s=>s.group===v.group.id&&s.online).length),[3,4,2]);
  const send=await Promise.all(selected.map(connect));
  const effects=[...EFFECTS.filter(f=>f.group!=='sync'),...SHOW_EFFECTS,LIVE_EFFECT];
  for(let i=0;i<3;i++){
    const g=views[i].group.id, other=(i+1)%3;
    const before=await snapshots();
    for(const fx of effects){
      await send[i]({t:'set',group:g,target:'all',set:{effect:fx.id}});
      const after=await snapshots();
      for(let j=0;j<3;j++) {
        if(i===j) assert.equal(after[j].scene.effect,fx.id);
        else assert.deepEqual(after[j].scene,before[j].scene);
      }
    }
    await send[i]({t:'set',group:views[other].group.id,target:'all',set:{effect:'rain'}},'nack');
    await send[i]({t:'global',group:g,set:{on:false}});
    await send[i]({t:'set',group:g,target:[selected[i],selected[other]],set:{effect:'relay'}});
    const current=await snapshots();
    assert.equal(current[i].scene.on,false);
    const prior=before[i].sticks;
    for (const s of current[i].sticks) {
      if (s.id===selected[i]) assert.deepEqual(s.own,{effect:'relay',on:true});
      else assert.deepEqual(s.own,prior.find(o=>o.id===s.id).own);
    }
    for(let j=0;j<3;j++)if(j!==i)assert.deepEqual(current[j].scene,before[j].scene);
    await send[i]({t:'global',group:g,set:{on:true}});
    await send[i]({t:'match',group:g});
  }
  console.log(effects.length+' effects × 3 groups, 3 stale commands, 3 mixed ID lists and isolated wakes passed.');
} finally {for (const ws of sockets) ws.close();mock.kill();}
