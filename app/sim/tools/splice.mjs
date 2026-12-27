// Writes the generated palette tables into fx2.js between the markers.
import { readFileSync, writeFileSync } from 'node:fs';
import { PALETTES, table } from './palgen.mjs';
const file = process.argv[2];
let src = readFileSync(file, 'utf8');
const fmt = (t) => t.map((c) => c.map((v) => +v.toFixed(4)));
let block = '// @@PALETTES@@\n';
for (const [name, p] of Object.entries(PALETTES)) {
  const t = fmt(table(p.stops, p.size, p));
  block += `// ${name}: ${p.size} entries${p.cyclic ? ', cyclic' : ''}\nexport const ${name} = new Float32Array([\n`;
  for (let k = 0; k < t.length; k += 4) block += '  ' + t.slice(k, k + 4).map((c) => c.join(', ')).join(',  ') + ',\n';
  block += ']);\n';
}
block += '// @@END@@';
if (src.includes('// @@END@@')) src = src.replace(/\/\/ @@PALETTES@@[\s\S]*\/\/ @@END@@/, block);
else src = src.replace('// @@PALETTES@@', block);
writeFileSync(file, src);
console.log('spliced', Object.keys(PALETTES).join(' '));
