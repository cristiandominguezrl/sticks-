// Run with node app/test/routes.mjs. No browser, network or controller needed.
import assert from 'node:assert/strict';
import { readFileSync, statSync } from 'node:fs';
import { currentPage, pageFor, gamePath, stickPath, libraryPath } from '../web/js/routes.js';

const web = new URL('../web/', import.meta.url);
const read = file => readFileSync(new URL(file,web),'utf8');
const html = read('index.html');
const manifest = JSON.parse(read('manifest.webmanifest'));
assert.equal(manifest.start_url, '/effects');
assert.equal(pageFor('/').path, manifest.start_url);
assert.match(html, /data-build="dev"/);
const nav = [...html.matchAll(/href="([^"]+)" data-tab="([^"]+)"/g)];
assert.deepEqual(nav.map(m => m[2]), ['effects','live','games','settings']);
for (const [,url,tab] of nav) assert.equal(pageFor(url).tab, tab);

const assets = new Set(manifest.icons.map(icon => icon.src));
for (const [,url] of html.matchAll(/<(?:link|script)\b[^>]*?\b(?:href|src)="([^"]+)"/g)) {
  assert.ok(url.startsWith('/'), 'nested pages need absolute asset paths');
  assets.add(url.slice(1));
}
for (const name of assets) {
  assert.ok(statSync(new URL(name,web)).isFile(), name);
  assert.equal(pageFor('/'+name), null);
  if (name.endsWith('.js')) {
    for (const [,ref] of read(name).matchAll(/(?:from\s*|import\s*\(?\s*)['"](\.\.?\/[^'"]+\.js)['"]/g)) {
      const url = new URL(ref, new URL(name,web));
      assert.ok(url.href.startsWith(web.href), ref);
      assets.add(url.href.slice(web.href.length));
    }
  }
}
const collections = [...html.matchAll(/data-library="([^"]+)"/g)].map(m => m[1]);
assert.deepEqual(collections, ['heroes', 'all', 'home']);
for (const name of collections) assert.equal(pageFor(libraryPath(name)).collection, name);
assert.match(html, /data-filter-fx/);
assert.doesNotMatch(html, /data-save-fx|data-add-current|data-scene-save|data-scene-list/);
for (const path of ['/effects/all','/effects/home','/live/demo','/games/scores','/settings/network','/settings/firmware']) {
  assert.equal(pageFor(path+'/').path,path);
  assert.equal(pageFor(path).tab,path.split('/')[1]);
}
// The sticks and their pages belong to the Sticks tab, whichever address they keep.
for (const path of ['/effects/sticks',stickPath('a123'),stickPath('a123',true)]) {
  assert.equal(pageFor(path+'/').path,path);
  assert.equal(pageFor(path).tab,'settings');
}
for (const id of ['puff','landing','upandover','baton','bonfire']) {
  assert.deepEqual(pageFor(gamePath(id)).gameArgs,[id]);
  assert.deepEqual(pageFor(gamePath(id,true)).gameArgs,[id,'tutorial']);
}
for (const [old,now] of [['/lights','/effects'],['/scenes','/effects'],
  ['/effects/favorites','/effects'],['/effects/scenes','/effects'],['/network/wifi','/settings/network'],
  ['/update','/settings/firmware'],['/party','/live'],['/parade','/live'],
  ['/settings','/effects/sticks'],['/settings/live-pads','/live']]) {
  assert.equal(pageFor(old).path,now);
  assert.equal(currentPage({pathname:'/games',hash:'#'+old.slice(1)}).path,now);
}
for (const path of ['/api/system','/games/unknown','/settings/bad','/effects/sticks/./foo']) {
  assert.equal(pageFor(path), null);
}
console.log('Verified four tabs, deep links, game tutorials, previous shortcuts and',assets.size,'linked files.');
