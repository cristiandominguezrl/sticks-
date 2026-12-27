// Run with node firmware/test/parade/pads.mjs. No songs or controller needed.
import { execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { makeDeck } from '../../../app/web/js/hits.js';

const root = fileURLToPath(new URL('../../', import.meta.url));
const dir = mkdtempSync(join(tmpdir(),'live-pads-'));
const binary = join(dir,'pads');
let rows;
try {
  execFileSync(process.env.CXX || 'c++', ['-std=c++11','-O2','-Wall','-Wextra','-Werror',
    '-Isrc','test/parade/pads.cpp','-o',binary], {cwd:root,stdio:'inherit'});
  rows = execFileSync(binary,[],{encoding:'utf8',maxBuffer:16*1024*1024}).trim().split('\n');
} finally {
  rmSync(dir,{recursive:true,force:true});
}
const maxima = {};
let count = 0;
for (const line of rows) {
  const [id, ...fields] = line.split(' ');
  const [t,index,n,hold,withColor,...values] = fields.map(Number);
  const deck = makeDeck(), start = 0xfffffc00;
  deck.start(id,start);
  if(hold && t>=hold) deck.stop(id,start+hold);
  const color = withColor ? [88/255,108/255,224/255] : null;
  const draw = deck.frame(start+t,index,4,n,color,index===1 ? Math.trunc(t*1024/470) : null);
  let j=0;
  for (let i=0; i<n; i+=1+Math.floor(n/23)) {
    const out = [.25,.25,.25];
    if (draw) draw(out,(i+.5)/n,i);
    for (const channel of out) {
      const error = Math.abs(channel-values[j++]);
      maxima[id] = Math.max(error,maxima[id] || 0);
      ++count;
    }
  }
  assert.equal(values.length,j);
}
console.log('Compared %d RGB channels at %d instants. Peak absolute errors:',count,rows.length,maxima);
for (const [id,peak] of Object.entries(maxima)) {
  assert.ok(peak < 1e-6, id+' error '+peak);
}
