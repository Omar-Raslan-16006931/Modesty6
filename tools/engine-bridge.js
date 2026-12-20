// Modesty 6 story bridge: runs the MIT gta6-save-editor engine (Ethan Aldrich) on one story save.
const M6 = (() => {
  const hx = h => (h >>> 0).toString(16).padStart(8, '0');
  const b64d = s => { const t = atob(s), u = new Uint8Array(t.length); for (let i = 0; i < t.length; i++) u[i] = t.charCodeAt(i); return u; };
  const b64e = u => { let s = ''; for (let i = 0; i < u.length; i += 0x8000) s += String.fromCharCode.apply(null, u.subarray(i, i + 0x8000)); return btoa(s); };
  let G = null; const g = () => G || (G = StorySkip.load(STORYFLOW));
  const OPTS = { ending: 'A', dropAhead: true, place: true };
  function open(b0, b1) {
    const c = SaveCore.openContainer(b64d(b0), b64d(b1));
    if (c.kind !== 'story' || !c.jsav) throw new Error('not a story save');
    return { c, texts: Object.fromEntries(c.jsav.entries.map(e => [hx(e.hash), e.text])) };
  }
  // missions: [{node, title, chapter, state, can:'back'|'skip'|''}] + chapters
  function list(b0, b1) {
    const { c, texts } = open(b0, b1), G = g();
    const ms = StorySkip.missions(G, texts).filter(m => m.kind === 'storymission' && m.title && !/^[0-9a-f]{8}$/.test(m.title));
    const seen = new Set(), out = [];
    for (const m of ms) { const k = m.title + '|' + m.chapter; if (seen.has(k)) continue; seen.add(k);
      out.push({ node: m.node, title: m.title, chapter: m.chapter, state: m.state }); }
    return JSON.stringify({ label: c.label, chapters: G.chapters.map(x => ({ n: x.n, title: x.title })), missions: out });
  }
  function make(b0, b1, target) {
    const { c, texts } = open(b0, b1), G = g();
    const ms = StorySkip.missions(G, texts);
    let r, how;
    const tryAll = fns => { let err; for (const [n, f] of fns) { try { r = f(); how = n; return; } catch (e) { err = err || e; } } throw err; };
    if (/^chapter \d$|^end$/.test(target)) tryAll([['skip', () => StorySkip.skip(G, texts, target, OPTS)], ['back', () => StorySkip.rewind(G, texts, target, OPTS)]]);
    else {
      const same = ms.filter(m => m.node === target), m = same[0];
      const nodes = m ? ms.filter(x => x.title === m.title && x.chapter === m.chapter).map(x => x.node) : [target];
      const fns = [];
      for (const n of nodes) { if ((ms.find(x => x.node === n) || {}).state === 'done') fns.push(['back', () => StorySkip.rewind(G, texts, n, OPTS)]); else fns.push(['skip', () => StorySkip.skip(G, texts, n, OPTS)]); }
      for (const n of nodes) fns.push(['back', () => StorySkip.rewind(G, texts, n, OPTS)]);
      tryAll(fns);
    }
    for (const [h, t] of Object.entries(r.texts)) { const e = c.jsav.entries.find(e => hx(e.hash) === h); if (!e) throw new Error('block ' + h + ' missing'); JSON.parse(t); e.text = t; }
    const R = r.report;
    if (R.label) c.newLabel = R.label.replace(/^\(Autosave\) /, "");
    if (R.headerPct !== undefined) c.newCompletion = R.headerPct;
    const w0 = new DataView(c.b0.buffer, c.b0.byteOffset).getUint32(0x154, true);
    try { c.newMenuWord = StorySkip.menuWord(G, w0, R).word; } catch (e) {}
    c.newTime = Math.floor(Date.now() / 1000);
    const out = SaveCore.buildContainer(c);
    const chk = SaveCore.openContainer(out.b0, out.b1), want = SaveCore.buildJsav(c.jsav);
    if (chk.raw.length !== want.length || chk.raw.some((x, i) => x !== want[i])) throw new Error('self-check failed: rebuilt save does not read back');
    return JSON.stringify({ how, label: c.newLabel || c.label, b0: b64e(out.b0), b1: b64e(out.b1), cash: R.cash || 0 });
  }
  return { list: (a, b) => { try { return list(a, b); } catch (e) { return JSON.stringify({ error: e.message }); } },
           make: (a, b, t) => { try { return make(a, b, t); } catch (e) { return JSON.stringify({ error: e.message }); } } };
})();
