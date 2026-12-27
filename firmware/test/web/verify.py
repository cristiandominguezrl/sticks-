"""Check the exact compressed assets emitted by PlatformIO, without a controller."""
import gzip
import hashlib
import json
import re
import subprocess
from pathlib import Path

header = Path(__file__).resolve().parents[2] / 'src/web_assets.h'
text = header.read_text()
assets, sizes = {}, {}
for name, payload, url in re.findall(r'uint8_t (kAsset\d+)\[\] = \{([\d,]+)\};  // (/\S+)', text):
    raw = bytes(map(int, payload.split(',')))
    sizes[url] = len(raw)
    row = re.search(r'\{"' + re.escape(url) + r'", "([^"]+)", (true|false), ' + name + r', (\d+)\}', text)
    assert row and int(row[3]) == len(raw), url
    assets[url] = gzip.decompress(raw) if row[2] == 'true' else raw
    if url.startswith('/assets/controller-'):
        assert row[2] == 'true' and row[1] == ('text/css' if url.endswith('.css') else 'text/javascript')
        digest = hashlib.sha256(assets[url]).hexdigest()[:12]
        assert url == f'/assets/controller-{digest}{Path(url).suffix}', url

html = assets['/index.html'].decode()
build = re.search(r'kWebBuild\[\] = "([a-f0-9]{10})"', text)[1]
assert f'data-build="{build}"' in html
assert not re.search('data-welcome|modulepreload|/assets/logos/|/js/|/css/', html)
assert 'data-awaiting-state' in html and 'class="load-retry" href="" target="_self"' in html
assert re.findall(r'data-tab="(\w+)"', html.split('<nav class="tabs"')[1].split('</nav>')[0]) == [
    'effects', 'live', 'games', 'settings']
links = re.findall(r'<(?:link|script)\b[^>]*?\b(?:href|src)="([^"]+)"', html)
manifest = json.loads(assets['/manifest.webmanifest'])
assert manifest['start_url'] == '/effects'
for link in links + [icon['src'] for icon in manifest['icons']]:
    assert '/' + link.lstrip('/') in assets, link
bundles = [url for url in links if url.endswith(('.css', '.js'))]
assert [Path(url).suffix for url in bundles] == ['.css', '.js']
assert all(url.startswith('/assets/controller-') for url in bundles)
assert not any(url.startswith(('/css/', '/js/', '/assets/logos/')) for url in assets)
assert not any(url.startswith('/assets/scenes/') for url in assets)
assert not re.search(r'data-(favorite|scene-)|>Favorites<|>Scenes<', html)
assert b'sticks-welcomed' not in assets[bundles[1]]
assert b'sticks.scenes.v1' not in assets[bundles[1]]
assert b'sticks.effects.favorites' not in assets[bundles[1]]
assert b'--visible-h' in assets[bundles[1]] and b'--app-h' not in assets[bundles[0]]
assert b'.screen.enter' not in assets[bundles[0]]
subprocess.run(['node', '--input-type=module', '--check'], input=assets[bundles[1]], check=True)
total = sum(sizes[url] for url in ['/index.html', *bundles])
print(f'App {build}: {len(assets)} files, {total} compressed bytes for HTML, CSS and JavaScript')
