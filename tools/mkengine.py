"""Builds manager/engine/engine.html: the story engine of gta6-save-editor (MIT, Ethan Aldrich,
github.com/0x000NULL/gta6-save-editor) taken from its built editor.html, plus our bridge.
usage: python tools/mkengine.py path/to/editor.html"""
import re, sys, pathlib
h = pathlib.Path(sys.argv[1]).read_text(encoding='utf-8')
ss = re.findall(r'<script[^>]*>(.*?)</script>', h, re.S)
signer, core, skip, page = ss[0], ss[1], ss[2], ss[3]
assert 'const WBSIGN' in signer and 'const SaveCore' in core and 'const StorySkip' in skip
i = page.index('const STORYFLOW = '); flow = page[i:page.index('\n', i)]
root = pathlib.Path(__file__).resolve().parent.parent
bridge = (root / 'tools' / 'engine-bridge.js').read_text(encoding='utf-8')
glue = r'''
async function m6run(op, target) {
  try {
    const get = async n => { const b = new Uint8Array(await (await fetch('https://m6engine.local/' + n, { cache: 'no-store' })).arrayBuffer()); let s = ''; for (let i = 0; i < b.length; i += 0x8000) s += String.fromCharCode.apply(null, b.subarray(i, i + 0x8000)); return btoa(s); };
    const a = await get('in0'), b = await get('in1');
    await new Promise(r => setTimeout(r, 10));
    chrome.webview.postMessage(op === 'list' ? M6.list(a, b) : M6.make(a, b, target));
  } catch (e) { chrome.webview.postMessage(JSON.stringify({ error: String(e && e.message || e) })); }
}
chrome.webview.postMessage(JSON.stringify({ ready: true }));
'''
lic = (root / 'manager' / 'engine' / 'SAVE-EDITOR-LICENSE.txt').read_text(encoding='utf-8')
out = ('<!doctype html><html><head><meta charset="utf-8"><title>Modesty 6 story engine</title></head><body>\n<!--\nStory engine from gta6-save-editor by Ethan Aldrich (github.com/0x000NULL/gta6-save-editor)\n'
       + lic + '\n-->\n' + ''.join(f'<script>{s}</script>\n' for s in (signer, core, skip, flow, bridge, glue)) + '</body></html>\n')
(root / 'manager' / 'engine' / 'engine.html').write_text(out, encoding='utf-8')
print('engine.html', len(out))
