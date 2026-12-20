/* Beatbench channel rack and mixer windows */
(() => {
const B = BB, $ = B.$, $$ = B.$$;

/* ================= channel rack ================= */
let lastN = -1; // channel count at the last render (-1 until the first one)
const csel = new Set(); // channels picked with Ctrl-click or Shift-click
const selChans = () => { const ids = csel.size ? csel : new Set([B.S.sel]); return B.S.channels.filter(c => ids.has(c.id)); };
function sub() { const p = B.curPat(), n = B.S.channels.length; $('#rackSub').textContent = `${p.name} · ${n} channel${n == 1 ? '' : 's'}${csel.size > 1 ? ` · ${csel.size} selected` : ''}`; }
function paintSel() { $$('#rows .row').forEach(r => { r.classList.toggle('sel', r.dataset.ch == B.S.sel); r.classList.toggle('msel', csel.has(r.dataset.ch)); }); sub(); }
const stepW = len => len * 24 + (len - 1) * 3 + (len / 4 - 1) * 4;
const stepI = (s, v) => `<i data-i="${s}" class="${(s >> 2) % 2 ? 'g' : ''}${v ? ' x' : ''}"${v && v < .99 ? ` style="--o:${(.3 + .7 * v).toFixed(2)}"` : ''}></i>`;
const paintStep = (el, v) => { el.classList.toggle('x', !!v); if (v && v < .99) el.style.setProperty('--o', (.3 + .7 * v).toFixed(2)); else el.style.removeProperty('--o'); };
function row(c, i, p, solo) {
  const d = p.data[c.id], name = B.esc(c.name), off = c.mute || (solo && !c.solo);
  const cells = c.type == 'vocal' ? voxLane(c, p) : d && d.notes.length ? mini(p, d) :
    `<div class="st" data-ch="${c.id}" data-h="Click to add or remove steps, drag to paint, right-click to erase. Scroll over a lit step to change its velocity; Shift-click for a soft hit.">${Array.from({length:p.len}, (_, s) => stepI(s, d ? +d.steps[s] : 0)).join('')}</div>`;
  return `<div class="row${c.id == B.S.sel ? ' sel' : ''}${csel.has(c.id) ? ' msel' : ''}${off ? ' muted' : ''}" data-ch="${c.id}" style="--c:${c.color}">
    <button class="led${c.mute ? '' : ' on'}" data-a="mute" aria-label="Mute ${name}" data-h="Channel on or off. Right-click to solo it."></button>
    ${B.knob('pan', c.pan, {min:-1, max:1, def:0, bi:true, label:c.name + ' pan', cls:'sm', color:c.color})}
    ${B.knob('vol', c.vol, {def:.8, label:c.name + ' volume', cls:'sm', color:c.color})}
    <button class="ins" data-a="ins" data-h="Mixer insert ${i + 1}. Click to open it in the mixer.">${i + 1}</button>
    <button class="cn" data-a="sel" data-h="Click to select and hear it. Ctrl-click to select several, Shift-click for a range. Double-click for ${c.type == 'sampler' ? 'the sampler' : 'the piano roll'}. Right-click for more.">${name}${c.duck && c.duck.src ? ' <small class="dk">ducked</small>' : ''}</button>
    ${cells}<span class="sdot"></span></div>`;
}
// a vocal track has takes instead of steps: they play from the playlist
function voxLane(c, p) {
  const n = (B.S.takes || []).filter(t => t.ch == c.id).length, used = B.S.clips.filter(k => k.a && B.take(k.a)?.ch == c.id).length;
  return `<div class="voxl" data-a="voc" style="width:${stepW(p.len)}px" data-h="A vocal track. Its takes play from the playlist in Song mode. Click to open the vocal studio."><svg viewBox="0 0 16 16" aria-hidden="true"><rect x="5.6" y="1.5" width="4.8" height="8" rx="2.4"/><path d="M3.4 7.6a4.6 4.6 0 0 0 9.2 0M8 12.2v2.4" fill="none" stroke="currentColor" stroke-width="1.3" stroke-linecap="round"/></svg><span>${n ? `${n} take${n == 1 ? '' : 's'}${used ? ` · ${used} clip${used == 1 ? '' : 's'} in the playlist` : ' · none in the playlist yet'}` : 'No takes yet'}</span><b>Open vocal studio</b></div>`;
}
function mini(p, d) {
  const ps = d.notes.map(n => n.p), lo = Math.min(...ps), hi = Math.max(...ps), span = Math.max(hi - lo, 1);
  return `<div class="mini" data-a="mini" style="width:${stepW(p.len)}px" data-h="This channel plays notes from the piano roll here. Click to edit them.">${d.notes.map(n => `<b style="left:${n.s / p.len * 100}%;width:${Math.max(1, n.l / p.len * 100 - .4)}%;top:${4 + (1 - (n.p - lo) / span) * 20}px"></b>`).join('')}<em>piano roll</em></div>`;
}
function insp() {
  const c = B.selCh();
  if (!c) { $('#insp').innerHTML = '<span>Add a channel to get started.</span>'; return; }
  if (c.type == 'vocal') {
    const n = (B.S.takes || []).filter(t => t.ch == c.id).length;
    $('#insp').innerHTML = `<div data-ch="${c.id}" style="display:contents">
      <span class="sw" style="--c:${c.color}"></span>
      <input id="chName" value="${B.esc(c.name)}" aria-label="Channel name" data-h="Rename the selected channel">
      <span class="vocinfo" data-h="The voice preset and auto-tune setting of this vocal track"><svg viewBox="0 0 16 16" aria-hidden="true"><rect x="5.6" y="1.5" width="4.8" height="8" rx="2.4"/><path d="M3.4 7.6a4.6 4.6 0 0 0 9.2 0M8 12.2v2.4" fill="none" stroke="currentColor" stroke-width="1.3" stroke-linecap="round"/></svg>${B.esc(c.vox.preset)}${c.vox.tune.on ? ' · auto-tune on' : ''} · ${n} take${n == 1 ? '' : 's'}</span>
      <button class="tb sm" data-a2="voc" data-h="Record, import, auto-tune and change the voice (F8)">Vocal studio</button>
      <button class="tb sm" data-a2="mixer" data-h="EQ, reverb, delay and sidechain for this vocal">Mixer</button>
      <button class="tb sm danger" data-a2="del" data-h="Delete this vocal track and its takes from the project">Delete</button></div>`;
    return;
  }
  if (c.type == 'sampler') {
    const m = c.smp, i = m.sid && B.smpInfo(m.sid), it = m.sid && B.lib.bySid(m.sid), nm = m.sid ? (it ? it.name : m.name || 'Sample') : 'No sound yet';
    $('#insp').innerHTML = `<div data-ch="${c.id}" style="display:contents">
      <span class="sw" style="--c:${c.color}"></span>
      <input id="chName" value="${B.esc(c.name)}" aria-label="Channel name" data-h="Rename the selected channel">
      <span class="sndc" data-h="The sample this channel plays. The arrows flip through the other sounds in its My sounds folder; click the name to open the sampler.">
        <button class="tb sm ic" data-a2="sprev" aria-label="Previous sound"><svg viewBox="0 0 16 16"><path d="M10 3.5 5.5 8l4.5 4.5"/></svg></button>
        <button class="tb sm sndn" data-a2="smp"><i style="background:${c.color}"></i><span>${B.esc(nm)}</span><small>${i ? (i.dur < 1 ? Math.round(i.dur * 1000) + ' ms' : i.dur.toFixed(1) + ' s') : m.sid && B.smpMissing(m.sid) ? 'missing' : 'sampler'}</small></button>
        <button class="tb sm ic" data-a2="snext" aria-label="Next sound"><svg viewBox="0 0 16 16"><path d="M6 3.5 10.5 8 6 12.5"/></svg></button></span>
      <span class="kl">Tone ${B.knob('tone', c.tone, {def:.6, label:c.name + ' tone', cls:'sm', color:c.color})}</span>
      <span class="kl">Tune ${B.knob('tune', c.tune || 0, {min:-24, max:24, def:0, bi:true, label:c.name + ' tune', cls:'sm', color:c.color})}</span>
      <button class="tb sm" data-a2="smp" data-h="Trim, fade, tune, stretch to the tempo, loop and chop this sample">Sampler</button>
      <button class="tb sm" data-a2="tools" data-h="Shift, reverse, fill, humanize or accent this channel's steps">Step tools ▾</button>
      <button class="tb sm" data-a2="roll" data-h="Edit this channel's notes">Piano roll</button>
      <button class="tb sm danger" data-a2="del" data-h="Delete this channel from the project">Delete</button></div>`;
    B.paintCtls($('#insp'));
    return;
  }
  const snd = B.SOUNDS[c.type] || B.SOUNDS.lead, synth = snd.kind == 'synth';
  $('#insp').innerHTML = `<div data-ch="${c.id}" style="display:contents">
    <span class="sw" style="--c:${c.color}"></span>
    <input id="chName" value="${B.esc(c.name)}" aria-label="Channel name" data-h="Rename the selected channel">
    <span class="sndc" data-h="The sound this channel plays. The arrows flip through similar sounds (hear them in the beat while it plays); click the name to browse every sound.">
      <button class="tb sm ic" data-a2="sprev" aria-label="Previous sound"><svg viewBox="0 0 16 16"><path d="M10 3.5 5.5 8l4.5 4.5"/></svg></button>
      <button class="tb sm sndn" data-a2="spick"><i style="background:${snd.color}"></i><span>${B.esc(snd.name)}</span>${B.shortName(c.type) == snd.name && !snd.name.includes(snd.cat.replace(/s$/, '')) ? `<small>${B.esc(snd.cat)}</small>` : ''}</button>
      <button class="tb sm ic" data-a2="snext" aria-label="Next sound"><svg viewBox="0 0 16 16"><path d="M6 3.5 10.5 8 6 12.5"/></svg></button></span>
    <span class="kl">Tone ${B.knob('tone', c.tone, {def:.6, label:c.name + ' tone', cls:'sm', color:c.color})}</span>
    <span class="kl">Tune ${B.knob('tune', c.tune || 0, {min:-24, max:24, def:0, bi:true, label:c.name + ' tune', cls:'sm', color:c.color})}</span>
    ${synth ? `<span class="kl">Attack ${B.knob('att', c.att || 0, {def:0, label:c.name + ' attack', cls:'sm', color:c.color})}</span>` : ''}
    <span class="kl">${synth ? 'Release' : 'Decay'} ${B.knob('rel', c.rel ?? 1 / 3, {def:1 / 3, label:c.name + (synth ? ' release' : ' decay'), cls:'sm', color:c.color})}</span>
    <button class="tb sm" data-a2="tools" data-h="Shift, reverse, fill, humanize or accent this channel's steps">Step tools ▾</button>
    <button class="tb sm" data-a2="roll" data-h="Edit this channel's notes">Piano roll</button>
    <button class="tb sm danger" data-a2="del" data-h="Delete this channel from the project">Delete</button></div>`;
  B.paintCtls($('#insp'));
}
function render() {
  const S = B.S, p = B.curPat(), solo = S.channels.some(c => c.solo);
  $('#patSel').innerHTML = S.patterns.map(x => `<option value="${x.id}"${x.id == p.id ? ' selected' : ''}>${B.esc(x.name)}</option>`).join('');
  $('#patLen').value = p.len;
  $('#patGroove').innerHTML = Object.entries(B.GROOVES_T).map(([k, n]) => `<option value="${k}"${k == (p.groove?.type || 'none') ? ' selected' : ''}>${n}</option>`).join('');
  for (const id of csel) if (!B.chan(id)) csel.delete(id);
  sub();
  // when channels are added and every row was visible, the rack grows to keep them all in view (like FL)
  const sc = $('#rackScroll'), lastBottom = () => { const r = $('#rows').lastElementChild; return r ? r.getBoundingClientRect().bottom : 0; };
  const fitted = sc.clientHeight > 0 && lastBottom() <= sc.getBoundingClientRect().bottom + 2, grew = lastN >= 0 && S.channels.length > lastN;
  lastN = S.channels.length;
  $('#rows').innerHTML = S.channels.map((c, i) => row(c, i, p, solo)).join('');
  B.paintCtls($('#rows'));
  B.refreshCtls();
  insp();
  now = [];
  if (fitted && grew && lastBottom() > sc.getBoundingClientRect().bottom + 2) B.win.fit('rack');
}
const localStep = step => {
  if (step < 0) return -1;
  if (B.S.mode == 'pattern') return step;
  const p = B.curPat(), k = B.S.clips.find(k => k.p == p.id && step >= k.s && step < k.s + B.clipLen(k));
  return k ? ((k.off || 0) + step - k.s) % p.len : -1;
};
B.localStep = localStep;
let now = [];
B.on('step', step => {
  if (!B.win.isOpen('rack')) return;
  now.forEach(e => e.classList.remove('now'));
  const l = localStep(step);
  now = l < 0 ? [] : $$(`#rows .st i[data-i="${l}"]`);
  now.forEach(e => { e.classList.add('now'); if (e.classList.contains('x')) { e.classList.remove('hit'); void e.offsetWidth; e.classList.add('hit'); } });
});
B.views.rack = {render, key:e => rackKey(e)};
// middle-drag pans the channel rack and the mixer, like the piano roll and playlist
for (const el of [$('#rackScroll'), document.querySelector('#w-mix .sc')]) if (el) B.pan(el, (dx, dy) => { el.scrollLeft += dx; el.scrollTop += dy; });

/* painting steps */
let paint = null;
$('#rows').addEventListener('pointerdown', e => {
  const i = e.target.closest('.st i'); if (!i) return;
  e.preventDefault();
  const ch = B.chan(i.parentNode.dataset.ch), c = B.cell(B.curPat(), ch.id), k = +i.dataset.i;
  B.commit();
  if (e.shiftKey && e.button == 0) {
    const v0 = +c.steps[k]; c.steps[k] = v0 && v0 <= .6 ? 1 : .5; paintStep(i, c.steps[k]);
    if (!B.audio.isPlaying() && B.cfg('audition')) B.audio.audition(ch);
    B.hint(`<b>Step velocity</b> ${Math.round(c.steps[k] * 100)}%`, true); B.save(); B.dirty('list'); return;
  }
  paint = {ch, c, v:e.button == 2 ? 0 : c.steps[k] ? 0 : 1};
  setStep(i, k);
});
let wheelT = 0;
$('#rows').addEventListener('wheel', e => {
  const i = e.target.closest('.st i'); if (!i || !i.classList.contains('x')) return;
  e.preventDefault();
  const ch = B.chan(i.parentNode.dataset.ch), c = B.cell(B.curPat(), ch.id), k = +i.dataset.i;
  B.c1();
  const v = B.clamp(Math.round(((+c.steps[k] || 1) + (e.deltaY < 0 ? .1 : -.1)) * 10) / 10, .1, 1);
  c.steps[k] = v; paintStep(i, v);
  B.hint(`<b>Step velocity</b> ${Math.round(v * 100)}%`, true);
  clearTimeout(wheelT); wheelT = setTimeout(() => { B.endGesture(); B.hintDefault(); B.dirty('list'); }, 500);
}, {passive:false});
function stepTools(ch) {
  const mod = fn => { B.commit(); fn(B.cell(B.curPat(), ch.id).steps); B.dirty('rack', 'list'); B.save(); };
  const every = n => a => a.forEach((_, i) => a[i] = i % n == 0 ? 1 : 0);
  return [
    {head:'Steps · ' + ch.name},
    {label:'Shift left', act:() => mod(a => a.push(a.shift()))},
    {label:'Shift right', act:() => mod(a => a.unshift(a.pop()))},
    {label:'Reverse', act:() => mod(a => a.reverse())},
    {label:'Fill every 2 steps', act:() => mod(every(2))},
    {label:'Fill every 4 steps', act:() => mod(every(4))},
    {label:'Fill every 8 steps', act:() => mod(every(8))},
    {label:'Accent the beats', act:() => mod(a => a.forEach((v, i) => { if (+v) a[i] = i % 4 == 0 ? 1 : .6; }))},
    {label:'Humanize velocity', act:() => mod(a => a.forEach((v, i) => { if (+v) a[i] = B.clamp(Math.round((+v) * (.72 + Math.random() * .28) * 100) / 100, .3, 1); }))},
    {label:'Reset velocity', act:() => mod(a => a.forEach((v, i) => { if (+v) a[i] = 1; }))},
    {label:'Clear steps', act:() => mod(a => a.fill(0))}
  ];
}
document.addEventListener('pointermove', e => {
  if (!paint) return;
  const el = document.elementFromPoint(e.clientX, e.clientY);
  if (el && el.matches('.st i') && el.parentNode.dataset.ch == paint.ch.id) setStep(el, +el.dataset.i);
});
document.addEventListener('pointerup', () => { if (paint) { paint = null; B.save(); B.dirty('list'); } });
function setStep(el, k) {
  if (!!+paint.c.steps[k] == !!paint.v) return;
  paint.c.steps[k] = paint.v; paintStep(el, paint.v);
  if (paint.v && !B.audio.isPlaying() && B.cfg('audition')) B.audio.audition(paint.ch);
}

/* sidechain helper */
B.setDuck = (ch, src, amt, rel) => {
  ch.duck = src ? {src, amt:amt ?? ch.duck?.amt ?? .7, rel:rel ?? ch.duck?.rel ?? .22} : null;
};
const kickOf = ch => B.S.channels.find(c => B.isKick(c) && c != ch);

/* rack clicks and menus */
function selectCh(id, hear = true) {
  B.S.sel = id;
  if (B.chan(id)?.type == 'sampler' && B.L.smpCh != id) { B.L.smpCh = id; B.dirty('smp'); }
  $$('#rows .row').forEach(r => r.classList.toggle('sel', r.dataset.ch == id));
  insp(); B.dirty('roll');
  if (hear && B.cfg('audition')) B.audio.audition(B.chan(id));
}
B.toggleMute = (ch, solo) => {
  B.commit();
  if (solo) ch.solo = !ch.solo; else ch.mute = !ch.mute;
  B.audio.ensure(); B.audio.sync(); B.dirty('rack', 'mix'); B.save();
};
$('#w-rack').addEventListener('click', e => {
  const a = e.target.closest('[data-a]');
  if (a) {
    const ch = B.chan(a.closest('[data-ch]').dataset.ch); if (!ch) return;
    if (a.dataset.a == 'mute') B.toggleMute(ch);
    else if (a.dataset.a == 'sel') {
      if (e.ctrlKey || e.metaKey) {
        if (!csel.size && B.S.sel) csel.add(B.S.sel);
        if (csel.has(ch.id)) { if (csel.size > 1) csel.delete(ch.id); } else csel.add(ch.id);
        B.S.sel = csel.has(ch.id) ? ch.id : [...csel][0];
        insp(); paintSel(); B.dirty('roll'); selHint();
      } else if (e.shiftKey && B.chan(B.S.sel)) {
        const all = B.S.channels, i0 = all.findIndex(c => c.id == B.S.sel), i1 = all.indexOf(ch);
        csel.clear(); all.slice(Math.min(i0, i1), Math.max(i0, i1) + 1).forEach(c => csel.add(c.id));
        paintSel(); selHint();
      } else { csel.clear(); selectCh(ch.id); paintSel(); }
    }
    else if (a.dataset.a == 'mini') { selectCh(ch.id, false); B.win.open('roll'); }
    else if (a.dataset.a == 'voc') { selectCh(ch.id, false); paintSel(); B.openVocal(ch.id); }
    else if (a.dataset.a == 'ins') { B.L.selMix = ch.id; B.win.open('mix'); B.dirty('mix'); }
    return;
  }
  const a2 = e.target.closest('[data-a2]'); if (!a2) return;
  const ch = B.selCh(); if (!ch) return;
  if (a2.dataset.a2 == 'roll') B.win.open('roll');
  if (a2.dataset.a2 == 'voc') B.openVocal(ch.id);
  if (a2.dataset.a2 == 'mixer') { B.L.selMix = ch.id; B.win.open('mix'); B.dirty('mix'); }
  if (a2.dataset.a2 == 'tools') { const r = a2.getBoundingClientRect(); B.menu(r.left, r.bottom + 4, stepTools(ch)); }
  if (a2.dataset.a2 == 'del') delCh(ch);
  if (a2.dataset.a2 == 'spick') B.pickSound({ch});
  if (a2.dataset.a2 == 'smp') B.openSampler(ch.id);
  if (a2.dataset.a2 == 'sprev') ch.type == 'sampler' ? B.stepSample(ch, -1) : B.stepSound(ch, -1);
  if (a2.dataset.a2 == 'snext') ch.type == 'sampler' ? B.stepSample(ch, 1) : B.stepSound(ch, 1);
});
const selHint = () => { if (csel.size > 1) B.hint(`<b>${csel.size} channels selected</b> · Alt+↑/↓ moves them, Ctrl+C/V copies their steps, Delete removes them, right-click for more`); };
const after = (...v) => { B.audio.ensure(); B.audio.sync(); B.dirty('rack', 'mix', ...v); B.save(); };
// move the selected channels one place up or down, keeping their order
function moveSel(d) {
  const a = B.S.channels, set = new Set(selChans()); if (!set.size) return;
  if (d < 0 ? set.has(a[0]) : set.has(a[a.length - 1])) { B.toast(d < 0 ? 'Already at the top' : 'Already at the bottom'); return; }
  B.commit();
  if (d < 0) { for (let i = 1; i < a.length; i++) if (set.has(a[i]) && !set.has(a[i - 1])) [a[i - 1], a[i]] = [a[i], a[i - 1]]; }
  else { for (let i = a.length - 2; i >= 0; i--) if (set.has(a[i]) && !set.has(a[i + 1])) [a[i], a[i + 1]] = [a[i + 1], a[i]]; }
  after();
}
function muteSel(on) { const l = selChans(); B.commit(); l.forEach(c => c.mute = on); after(); }
function cloneSel() {
  const l = selChans(); if (!l.length) return; B.commit(); csel.clear();
  l.forEach(ch => {
    const c = JSON.parse(JSON.stringify(ch)); c.id = B.nid(); c.name += ' 2'; c.solo = false;
    B.S.channels.splice(B.S.channels.indexOf(ch) + 1, 0, c);
    B.S.patterns.forEach(p => { if (p.data[ch.id]) p.data[c.id] = JSON.parse(JSON.stringify(p.data[ch.id])); });
    csel.add(c.id); B.S.sel = c.id;
  });
  if (csel.size == 1) csel.clear();
  after('roll'); B.toast(l.length == 1 ? `${l[0].name} cloned` : `${l.length} channels cloned`);
}
function clearSel() { const l = selChans(), p = B.curPat(); B.commit(); l.forEach(c => delete p.data[c.id]); B.dirty('rack', 'roll', 'list'); B.save(); B.toast(`Cleared ${l.length == 1 ? l[0].name : l.length + ' channels'} in ${p.name}`); }
function deleteSel() {
  const l = selChans(); if (!l.length) return;
  if (l.length == 1) { delCh(l[0]); csel.clear(); return; }
  B.commit(); const ids = new Set(l.map(c => c.id));
  B.S.channels = B.S.channels.filter(c => !ids.has(c.id));
  B.S.patterns.forEach(p => ids.forEach(id => delete p.data[id]));
  B.S.channels.forEach(c => { if (c.duck && ids.has(c.duck.src)) c.duck = null; });
  B.S.autos = B.S.autos.filter(a => !ids.has(a.ch));
  dropTakes(ids);
  csel.clear(); B.S.sel = B.S.channels[0] && B.S.channels[0].id;
  after('roll', 'list'); B.toast(`${l.length} channels deleted · Ctrl+Z brings them back`);
}
// copy the steps and notes of the selected channels in this pattern, and paste them into others
function copyCells() {
  const l = selChans(), p = B.curPat(); if (!l.length) return;
  B.CB.cells = l.map(c => ({name:c.name, d:JSON.parse(JSON.stringify(p.data[c.id] || {steps:[], notes:[]}))}));
  B.toast(`Copied the steps and notes of ${l.length == 1 ? l[0].name : l.length + ' channels'} · select a channel and press Ctrl+V`);
}
function pasteCells() {
  const cb = B.CB.cells, l = selChans(), p = B.curPat();
  if (!cb || !cb.length) { B.toast('Nothing to paste · copy a channel with Ctrl+C first'); return; }
  if (!l.length) return;
  B.commit();
  const n = cb.length == 1 ? l.length : Math.min(cb.length, l.length);
  for (let i = 0; i < n; i++) p.data[l[i].id] = JSON.parse(JSON.stringify((cb.length == 1 ? cb[0] : cb[i]).d));
  B.dirty('rack', 'roll', 'list'); B.save();
  B.toast(`Pasted into ${n == 1 ? l[0].name : n + ' channels'}`);
}
function rackKey(e) {
  const k = e.key, kl = k.toLowerCase(), mod = e.ctrlKey || e.metaKey;
  if (mod && kl == 'a') { e.preventDefault(); B.S.channels.forEach(c => csel.add(c.id)); paintSel(); selHint(); return true; }
  if (mod && kl == 'd') { e.preventDefault(); csel.clear(); paintSel(); return true; }
  if (k == 'Escape' && csel.size) { csel.clear(); paintSel(); return true; }
  if (e.altKey && (k == 'ArrowUp' || k == 'ArrowDown')) { e.preventDefault(); moveSel(k == 'ArrowUp' ? -1 : 1); return true; }
  if (mod && kl == 'c') { e.preventDefault(); copyCells(); return true; }
  if (mod && kl == 'v') { e.preventDefault(); pasteCells(); return true; }
  // Delete only acts on channels picked with Ctrl or Shift, so a stray key press can't remove the channel you're editing
  if ((k == 'Delete' || k == 'Backspace') && csel.size) { e.preventDefault(); deleteSel(); return true; }
  return false;
}
B.on('reload', () => csel.clear());
B.on('escape', () => { if (csel.size) { csel.clear(); paintSel(); } });
// a deleted vocal track's takes and their clips go too (Ctrl+Z brings them back)
function dropTakes(ids) {
  if (!(B.S.takes || []).some(t => ids.has(t.ch))) return;
  B.S.takes = B.S.takes.filter(t => !ids.has(t.ch));
  B.S.clips = B.S.clips.filter(k => !k.a || B.take(k.a));
  B.audio.refreshClips(); B.dirty('voc');
}
function delCh(ch) {
  B.commit();
  B.S.channels = B.S.channels.filter(c => c != ch);
  dropTakes(new Set([ch.id]));
  B.S.patterns.forEach(p => delete p.data[ch.id]);
  B.S.channels.forEach(c => { if (c.duck && c.duck.src == ch.id) c.duck = null; });
  B.S.autos = B.S.autos.filter(a => a.ch != ch.id);
  B.S.sel = B.S.channels[0] && B.S.channels[0].id;
  B.audio.sync(); B.dirty('rack', 'mix', 'roll', 'list'); B.save(); B.toast(ch.name + ' deleted · Ctrl+Z brings it back');
}
$('#w-rack').addEventListener('dblclick', e => { const n = e.target.closest('.cn'); if (!n) return; const id = n.closest('[data-ch]').dataset.ch; selectCh(id, false); if (B.chan(id)?.type == 'vocal') B.openVocal(id); else if (B.chan(id)?.type == 'sampler') B.openSampler(id); else B.win.open('roll'); });
$('#w-rack').addEventListener('contextmenu', e => {
  const led = e.target.closest('.led'); if (led) { B.toggleMute(B.chan(led.closest('[data-ch]').dataset.ch), true); return; }
  const n = e.target.closest('.cn'); if (!n) return;
  const ch = B.chan(n.closest('[data-ch]').dataset.ch);
  if (csel.size > 1 && csel.has(ch.id)) {
    const l = selChans(), anyOn = l.some(c => !c.mute);
    B.menu(e.clientX, e.clientY, [
      {head:`${l.length} channels`},
      {label:'Move up (Alt+↑)', act:() => moveSel(-1)},
      {label:'Move down (Alt+↓)', act:() => moveSel(1)},
      {label:anyOn ? `Mute ${l.length} channels` : `Unmute ${l.length} channels`, act:() => muteSel(anyOn)},
      {label:`Clone ${l.length} channels`, act:cloneSel},
      {label:'Copy their steps and notes (Ctrl+C)', act:copyCells},
      {label:'Paste steps and notes (Ctrl+V)', act:pasteCells},
      {label:'Clear them in this pattern', act:clearSel},
      {sep:1},
      {label:`Delete ${l.length} channels`, act:deleteSel},
      {label:'Deselect (Ctrl+D)', act:() => { csel.clear(); paintSel(); }}
    ]);
    return;
  }
  csel.clear(); selectCh(ch.id, false); paintSel();
  const idx = B.S.channels.indexOf(ch), kick = kickOf(ch);
  const move = d => { B.commit(); const a = B.S.channels; a.splice(idx, 1); a.splice(B.clamp(idx + d, 0, a.length), 0, ch); B.dirty('rack', 'mix'); B.save(); };
  if (ch.type == 'vocal') {
    B.menu(e.clientX, e.clientY, [
      {head:ch.name},
      {label:'Rename', act:() => { const i = $('#chName'); i.focus(); i.select(); }},
      {label:'Open vocal studio (F8)', act:() => B.openVocal(ch.id)},
      {label:'Open in mixer', act:() => { B.L.selMix = ch.id; B.win.open('mix'); B.dirty('mix'); }},
      ...ascItems(ch),
      {sep:1},
      {label:'Move up', act:() => move(-1)},
      {label:'Move down', act:() => move(1)},
      {label:'Delete vocal track', act:() => delCh(ch)}
    ]);
    return;
  }
  const smp = ch.type == 'sampler';
  B.menu(e.clientX, e.clientY, [
    {head:ch.name},
    {label:'Rename', act:() => { const i = $('#chName'); i.focus(); i.select(); }},
    ...(smp ? [{label:'Open the sampler', act:() => B.openSampler(ch.id)}, {label:'Change sample…', act:() => B.pickSound({ch, cat:'__my'})}]
      : [{label:'Change sound…', act:() => B.pickSound({ch})}, {label:'Sample this sound (make it a sampler)', act:() => B.sampleChannel(ch)}]),
    {label:'Piano roll', act:() => B.win.open('roll')},
    {label:'Open in mixer', act:() => { B.L.selMix = ch.id; B.win.open('mix'); B.dirty('mix'); }},
    ...ascItems(ch),
    ...(kick ? [{label:ch.duck && ch.duck.src == kick.id ? `Stop ducking to ${kick.name}` : `Duck when ${kick.name} plays (sidechain)`, act:() => { B.commit(); B.setDuck(ch, ch.duck && ch.duck.src == kick.id ? null : kick.id); B.dirty('rack', 'mix'); B.save(); B.toast(ch.duck ? `${ch.name} now ducks when ${kick.name} plays` : 'Sidechain removed'); }}] : []),
    {sep:1},
    {label:'Clone channel', act:() => { B.commit(); const c = JSON.parse(JSON.stringify(ch)); c.id = B.nid(); c.name += ' 2'; c.solo = false; B.S.channels.splice(idx + 1, 0, c); B.S.patterns.forEach(p => { if (p.data[ch.id]) p.data[c.id] = JSON.parse(JSON.stringify(p.data[ch.id])); }); B.S.sel = c.id; B.audio.sync(); B.dirty('rack', 'mix'); B.save(); }},
    {label:'Move up', act:() => move(-1)},
    {label:'Move down', act:() => move(1)},
    {label:'Copy steps and notes (Ctrl+C)', act:copyCells},
    {label:'Paste steps and notes (Ctrl+V)', act:pasteCells},
    {label:'Clear in this pattern', act:() => { B.commit(); delete B.curPat().data[ch.id]; B.dirty('rack', 'roll', 'list'); B.save(); }},
    {label:'Delete channel', act:() => delCh(ch)},
    {sep:1},
    ...stepTools(ch)
  ]);
});
// the automatic sidechain from the channel's own menu: duck it or leave it out
function ascItems(ch) {
  if (B.ascSources().includes(ch)) return [{label:'Triggers the automatic sidechain…', act:() => B.win.open('sc')}];
  if (ch.duck && ch.duck.src) return [];
  const inn = B.ascIn(ch), on = !!(B.S.asc && B.S.asc.on);
  return [{label:`${inn ? '✓ Ducks with' : 'Duck with'} the automatic sidechain${on ? '' : ' (switched off)'}`, act:() => { B.ascSetChan(ch.id, {on:!inn}); B.toast(`${ch.name} ${inn ? 'left out of' : 'ducks with'} the automatic sidechain`); }}];
}
$('#rackAdd').onclick = () => B.pickSound();
$('#rackAddVoc').onclick = () => B.addVocalTrack();
$('#rackAddSmp').onclick = () => { const c = B.addSampler(); B.openSampler(c.id); };
// drop a sound on empty space to add a channel, or onto a channel to swap its sound
const clearDrop = () => $$('#rows .row.drop').forEach(x => x.classList.remove('drop'));
$('#w-rack').addEventListener('dragover', e => {
  const ty = e.dataTransfer.types; if (!ty.includes('text/bb-snd') && !ty.includes('text/bb-lib') && !ty.includes('Files')) return;
  e.preventDefault();
  const r = e.target.closest('#rows .row');
  $$('#rows .row.drop').forEach(x => { if (x != r) x.classList.remove('drop'); });
  if (r) r.classList.add('drop');
});
$('#w-rack').addEventListener('dragleave', e => { if (!e.relatedTarget || !$('#w-rack').contains(e.relatedTarget)) clearDrop(); });
$('#w-rack').addEventListener('drop', e => {
  const s = e.dataTransfer.getData('text/bb-snd'), lid = e.dataTransfer.getData('text/bb-lib'); clearDrop();
  const r = e.target.closest('#rows .row'), ch = r && B.chan(r.dataset.ch);
  // sounds from My sounds: onto a channel (it becomes a sampler with that sound), or each as a new sampler channel
  if (lid) {
    e.preventDefault();
    const its = lid.split(',').map(B.lib.item).filter(Boolean); if (!its.length) return;
    if (ch && ch.type != 'vocal') { B.useLibItem(its[0], ch); its.slice(1).forEach(it => B.addSampler(it.sid, it.name, {quiet:true})); }
    else its.forEach((it, i) => B.addSampler(it.sid, it.name, {quiet:i < its.length - 1}));
    return;
  }
  // audio files from your computer: into My sounds, then onto the channel or as new sampler channels
  const fs = B.audioFiles(e.dataTransfer.files);
  if (fs.length) { e.preventDefault(); B.smpLoadFiles(fs, ch && ch.type != 'vocal' ? ch : null); return; }
  if (!s || !B.SOUNDS[s]) return;
  e.preventDefault();
  if (ch && ch.type != 'vocal') {
    B.setSound(ch, s); B.toast(`${ch.name} now plays ${B.SOUNDS[s].name}`);
  } else B.addChannel(s);
});
$('#patSel').onchange = e => B.selectPattern(e.target.value);
const stepPat = d => { const a = B.S.patterns, i = a.indexOf(B.curPat()); B.selectPattern(a[(i + d + a.length) % a.length].id); };
$('#patPrev').onclick = () => stepPat(-1);
$('#patNext').onclick = () => stepPat(1);
$('#patNew').onclick = () => B.newPattern(false);
$('#patClone').onclick = () => B.newPattern(true);
$('#patRen').onclick = () => B.editPattern(B.S.cur, $('#patSel'));
$('#patSel').addEventListener('contextmenu', e => { e.preventDefault(); B.patMenu(B.S.cur, e.clientX, e.clientY, $('#patSel')); });
$('#patLen').onchange = e => { B.commit(); const p = B.curPat(); p.len = +e.target.value; Object.keys(p.data).forEach(id => B.cell(p, id)); B.dirty('rack', 'roll', 'list'); B.save(); };
$('#patGroove').onchange = e => { B.commit(); const p = B.curPat(); p.groove = {type:e.target.value, amt:p.groove?.amt ?? .5}; B.save(); B.toast(e.target.value == 'none' ? 'Groove off' : `${B.GROOVES_T[e.target.value]} groove on ${p.name}`); };
$('#insp').addEventListener('input', e => {
  const c = B.selCh(); if (!c) return;
  if (e.target.id == 'chName') { B.c1(); c.name = e.target.value; const n = $(`#rows .row[data-ch="${c.id}"] .cn`); if (n) n.firstChild.textContent = c.name; }
});
$('#insp').addEventListener('change', e => {
  const c = B.selCh(); if (!c) return;
  if (e.target.id == 'chName') { B.endGesture(); B.dirty('mix', 'roll', 'list'); }
});

/* ================= mixer ================= */
const eqResp = (f, g) => {
  const lo = g[0] / (1 + (f / 180) ** 2), hi = g[2] / (1 + (5200 / f) ** 2), oct = Math.log2(f / 1100), mid = g[1] * Math.exp(-(oct * oct) / (2 * .75 * .75));
  return lo + mid + hi;
};
function eqPath(g) {
  let d = '';
  for (let x = 0; x <= 240; x += 4) { const f = 30 * Math.pow(16000 / 30, x / 240), y = 48 - eqResp(f, g) * 3.2; d += (x ? 'L' : 'M') + x + ' ' + y.toFixed(1); }
  return d;
}
function drawEq() {
  const svg = $('#eqc'), ch = B.chan(B.L.selMix); if (!svg || !ch) return;
  const d = eqPath(ch.eq);
  svg.querySelector('.ln').setAttribute('d', d);
  svg.querySelector('.ar').setAttribute('d', d + 'L240 48L0 48Z');
}
const eqBox = (color, curve) => `<div class="eqw" data-h="Live spectrum of this insert${curve ? ', with the EQ curve on top' : ''}"><canvas id="spec"></canvas>${curve ? `<svg id="eqc" viewBox="0 0 240 96" preserveAspectRatio="none"><path d="M0 48H240" stroke="#3a414e" stroke-dasharray="3 4" fill="none"/><path class="ar" fill="${color}" fill-opacity=".14"/><path class="ln" fill="none" stroke="${color}" stroke-width="2"/></svg>` : ''}</div>`;
// the automatic sidechain, shown with the master strip; the Sidechain window has the rest
const miniPath = a => {
  const n = 60, amt = a.amt ?? .6, pts = Array.from({length:n + 1}, (_, i) => { const x = i / n; return [x * 100, 4 + (1 - (1 - amt * (1 - B.ascCurve(a.curve, x)))) * 32]; });
  const l = 'M' + pts.map(p => p[0].toFixed(1) + ' ' + p[1].toFixed(1)).join('L');
  return {l, f:l + 'L100 36L0 36Z'};
};
function ascBox() {
  const a = B.asc(), on = a.on, m = miniPath(a), all = [...B.ASC_PRESETS, ...(B.L.ascPresets || [])];
  return `<div class="fxs asc${on ? ' on' : ''}" id="ascBox" data-g="mix-autosc"><h4>Automatic sidechain <span class="seg sm"><button data-asc="off" class="${on ? '' : 'on'}">Off</button><button data-asc="on" class="${on ? 'on' : ''}">On</button></span></h4>
    <label class="ascr">Preset <select id="ascPre" aria-label="Sidechain preset">${all.map(p => `<option${a.preset == p.name ? ' selected' : ''}>${B.esc(p.name)}</option>`).join('')}${all.some(p => p.name == a.preset) ? '' : `<option value="Custom" selected>${B.esc(B.ascLabel(a))}</option>`}</select></label>
    <svg class="ascmini" viewBox="0 0 100 40" preserveAspectRatio="none" data-ascedit data-h="The dip after each hit. Click to edit it in the Sidechain window."><path class="f" d="${m.f}"/><path class="l" d="${m.l}"/></svg>
    <div class="fxk"><div>${B.knob('ascamt', a.amt, {def:.6, scope:'g', label:'Sidechain depth (right-click to automate it)'})}Depth</div><div><button class="tb sm" data-ascedit data-h="Draw the curve, pick the trigger, set each channel's depth, duck only the lows">Edit…</button></div><div></div></div>
    <p>${on ? B.esc(B.ascSummary()) + '.' : 'Bass, synths, pads and vocals duck under the kick so it punches through. Drums are left alone unless you add them.'}</p></div>`;
}
function ascLine(ch) {
  const a = B.S.asc; if (!a || !a.on) return '';
  if (B.ascSources().includes(ch)) return '<p class="ascl">This channel triggers the automatic sidechain.</p>';
  if (ch.duck && ch.duck.src) return '<p class="ascl">Its own sidechain below replaces the automatic one.</p>';
  const inn = B.ascIn(ch), d = Math.round(B.ascDepth(ch) * 100);
  return `<p class="ascl">${inn ? `Ducks with the automatic sidechain${d < 100 ? ` at ${d}% depth` : ''}.` : 'Left out of the automatic sidechain.'} <button class="tb xs" data-ascin="${ch.id}">${inn ? 'Leave it out' : 'Include it'}</button></p>`;
}
function fx() {
  const S = B.S, id = B.L.selMix, ch = B.chan(id);
  if (!ch) {
    const cm = S.clip.mode;
    $('#fx').innerHTML = `<h3><i style="background:var(--ink)"></i>Master</h3>
      ${eqBox('#dfe3ea', false)}
      <div class="fxk">
        <div>${B.knob('master', S.master, {min:0, max:1.2, def:.85, scope:'g', label:'Master volume', cls:'lg'})}Volume</div>
        <div>${B.knob('mwid', S.mwid ?? 1, {min:0, max:2, def:1, scope:'g', label:'Master stereo width', cls:'lg'})}Width</div>
        <div>${B.knob('clipdrive', S.clip.drive, {min:0, max:1, def:.3, scope:'g', label:'Clipper drive', cls:'lg'})}Clip drive</div>
      </div>
      <div class="fxs" data-g="mix-clipper"><h4>Clipper <span class="seg sm" id="clipMode">${['off', 'soft', 'hard'].map(m => `<button data-clip="${m}" class="${cm == m ? 'on' : ''}">${m[0].toUpperCase() + m.slice(1)}</button>`).join('')}</span></h4>
        <canvas class="scope" id="scope" data-h="Master waveform. Red means the clipper is cutting peaks."></canvas>
        <p>Soft rounds off peaks for warmth, hard cuts them flat for loudness. Clip drive pushes the mix into it.</p></div>
      ${ascBox()}
      <div class="slot">Glue compressor<span class="led on"></span></div><div class="slot">Limiter<span class="led on"></span></div>`;
  } else {
    const n = S.channels.indexOf(ch) + 1, others = S.channels.filter(c => c != ch), src = ch.duck && ch.duck.src;
    $('#fx').innerHTML = `<div data-ch="${ch.id}" style="display:contents">
      <h3><i style="background:${ch.color}"></i>${B.esc(ch.name)} · insert ${n}</h3>
      ${eqBox(ch.color, true)}
      <div class="fxk">
        <div>${B.knob('eq0', ch.eq[0], {min:-12, max:12, def:0, bi:true, label:ch.name + ' low EQ', cls:'lg', color:ch.color})}Low</div>
        <div>${B.knob('eq1', ch.eq[1], {min:-12, max:12, def:0, bi:true, label:ch.name + ' mid EQ', cls:'lg', color:ch.color})}Mid</div>
        <div>${B.knob('eq2', ch.eq[2], {min:-12, max:12, def:0, bi:true, label:ch.name + ' high EQ', cls:'lg', color:ch.color})}High</div>
        <div>${B.knob('drv', ch.drv || 0, {def:0, label:ch.name + ' drive (saturation)', color:ch.color})}Drive</div>
        <div>${B.knob('wid', ch.wid || 0, {def:0, label:ch.name + ' stereo width', color:ch.color})}Width</div>
        ${ch.type == 'vocal' ? '' : `<div>${B.knob('tone', ch.tone, {def:.6, label:ch.name + ' tone', color:ch.color})}Tone</div>`}
        <div>${B.knob('rev', ch.rev, {def:.1, label:ch.name + ' reverb send', color:ch.color})}Reverb</div>
        <div>${B.knob('dly', ch.dly, {def:0, label:ch.name + ' delay send', color:ch.color})}Delay</div>
        <div>${B.knob('pan', ch.pan, {min:-1, max:1, def:0, bi:true, label:ch.name + ' pan', color:ch.color})}Pan</div>
      </div>
      ${ch.type == 'vocal' ? `<p class="vocln">Auto-tune, voice changer and presets for ${B.esc(ch.name)} are in the <button class="lnk" data-openvoc="${ch.id}">vocal studio</button>.</p>` : ''}
      ${ascLine(ch)}
      <div class="fxs" data-g="mix-sidechain"><h4>Sidechain <select id="duckSrc" aria-label="Duck when this channel plays"><option value="">Off</option>${others.map(c => `<option value="${c.id}"${c.id == src ? ' selected' : ''}>When ${B.esc(c.name)} plays</option>`).join('')}</select></h4>
        <div class="fxk">
          <div>${B.knob('damt', ch.duck?.amt ?? .7, {def:.7, label:ch.name + ' duck amount', color:ch.color})}Amount</div>
          <div>${B.knob('drel', ch.duck?.rel ?? .22, {min:.04, max:.6, def:.22, label:ch.name + ' duck release', color:ch.color})}Release</div>
          <div></div>
        </div>
        <p>Dips this channel every time the source plays, for that pumping sidechain feel. Right-click knobs to automate them.</p></div></div>`;
    drawEq();
  }
  B.paintCtls($('#fx'));
}
function renderMix() {
  const S = B.S, solo = S.channels.some(c => c.solo), ascOn = !!(S.asc && S.asc.on), ascT = new Set(ascOn ? B.ascTargets().map(c => c.id) : []);
  if (B.L.selMix != 'master' && !B.chan(B.L.selMix)) B.L.selMix = 'master';
  $('#mixSub').textContent = `${S.channels.length} inserts · master`;
  $('#strips').innerHTML = `<div class="strip${B.L.selMix == 'master' ? ' sel' : ''}" data-strip="master" style="--c:var(--ink)">
      <div class="nm">Master</div><div class="num">M</div>
      <div class="fz"><div class="mtr" data-m="master"><b><i></i></b><b><i></i></b></div>${B.fader('master', S.master, {min:0, max:1.2, def:.85, scope:'g', label:'Master volume'})}</div>
      <div class="ms"><span>${S.clip.mode == 'off' ? 'Out' : 'Clip ' + S.clip.mode}</span></div></div>` +
    S.channels.map((c, i) => `<div class="strip${B.L.selMix == c.id ? ' sel' : ''}" data-ch="${c.id}" data-strip="${c.id}" style="--c:${c.color}">
      <div class="nm" title="${B.esc(c.name)}">${B.esc(c.name)}</div><div class="num">${i + 1}${c.duck && c.duck.src ? ' · SC' : ascOn && ascT.has(c.id) ? ' · auto' : ''}</div>
      ${B.knob('pan', c.pan, {min:-1, max:1, def:0, bi:true, label:c.name + ' pan', color:c.color})}
      <div class="fz"><div class="mtr" data-m="${c.id}"><b><i></i></b><b><i></i></b></div>${B.fader('vol', c.vol, {def:.8, label:c.name + ' volume'})}</div>
      <div class="ms"><button class="led${c.mute ? '' : ' on'}" data-a="mute" aria-label="Mute ${B.esc(c.name)}" data-h="On or off (mute)"></button><button class="led so${c.solo ? ' on' : ''}" data-a="solo" aria-label="Solo ${B.esc(c.name)}" data-h="Solo: hear only soloed channels"></button></div>
      </div>`).join('');
  $$('#strips .strip').forEach(s => { if (s.dataset.ch && (B.chan(s.dataset.ch).mute || (solo && !B.chan(s.dataset.ch).solo))) s.style.opacity = .6; });
  B.paintCtls($('#strips'));
  fx();
}
B.views.mix = {render:renderMix};
$('#strips').addEventListener('click', e => {
  const a = e.target.closest('[data-a]');
  if (a) { const ch = B.chan(a.closest('[data-ch]').dataset.ch); if (ch) B.toggleMute(ch, a.dataset.a == 'solo'); return; }
  if (e.target.closest('.ctl')) return;
  const s = e.target.closest('[data-strip]'); if (!s) return;
  B.L.selMix = s.dataset.strip;
  $$('#strips .strip').forEach(x => x.classList.toggle('sel', x == s));
  fx(); B.saveL();
});
$('#fx').addEventListener('change', e => {
  if (e.target.id == 'ascPre') { if (B.ascPreset(e.target.value)) B.toast(`Sidechain: ${e.target.value} · ${B.ascSummary()}`); return; }
  if (e.target.id == 'duckSrc') { const ch = B.chan(B.L.selMix); if (!ch) return; B.commit(); B.setDuck(ch, e.target.value || null); B.dirty('rack', 'mix'); B.save(); B.toast(ch.duck ? `${ch.name} ducks when ${B.chan(ch.duck.src).name} plays` : 'Sidechain off'); }
});
$('#fx').addEventListener('click', e => {
  const ov = e.target.closest('[data-openvoc]'); if (ov) { B.openVocal(ov.dataset.openvoc); return; }
  const on = e.target.closest('[data-asc]'); if (on) { B.setAsc(on.dataset.asc == 'on'); return; }
  if (e.target.closest('[data-ascedit]')) { B.win.open('sc'); return; }
  const x = e.target.closest('[data-ascin]'); if (x) { const c = B.chan(x.dataset.ascin); if (c) B.ascSetChan(c.id, {on:!B.ascIn(c)}); return; }
  const b = e.target.closest('[data-clip]'); if (!b) return;
  B.commit(); B.S.clip.mode = b.dataset.clip; B.audio.ensure(); B.audio.sync(); B.save(); renderMix();
});
B.on('param', (scope, k) => { if (k.startsWith('eq') && scope == B.L.selMix) drawEq(); });

/* live spectrum and scope */
let sm = null, smId = '';
function sizeCv(cv) { const d = devicePixelRatio || 1, w = cv.clientWidth, h = cv.clientHeight; if (cv.width != Math.round(w * d)) { cv.width = Math.round(w * d); cv.height = Math.round(h * d); } const g = cv.getContext('2d'); g.setTransform(d, 0, 0, d, 0, 0); return [g, w, h]; }
function drawSpec() {
  const cv = $('#spec'); if (!cv || !cv.clientWidth) return;
  const id = B.chan(B.L.selMix) ? B.L.selMix : 'master', data = B.audio.spectrum(id); if (!data) return;
  if (!sm || smId != id) { sm = new Float32Array(data.length).fill(-100); smId = id; }
  const [g, w, h] = sizeCv(cv), ny = B.audio.rate() / 2, col = B.chan(id)?.color || '#dfe3ea';
  g.clearRect(0, 0, w, h);
  g.beginPath(); g.moveTo(0, h);
  for (let x = 0; x <= w; x += 2) {
    const f = 30 * Math.pow(16000 / 30, x / w), i = Math.min(data.length - 1, Math.round(f / ny * data.length));
    sm[i] = Math.max(data[i], sm[i] - 1.5);
    const y = h - B.clamp((sm[i] + 95) / 85, 0, 1) * h;
    g.lineTo(x, y);
  }
  g.lineTo(w, h); g.closePath();
  g.fillStyle = col; g.globalAlpha = .2; g.fill(); g.globalAlpha = .55; g.strokeStyle = col; g.lineWidth = 1; g.stroke(); g.globalAlpha = 1;
}
function drawScope() {
  const cv = $('#scope'); if (!cv || !cv.clientWidth) return;
  const d = B.audio.wave(); if (!d) return;
  const [g, w, h] = sizeCv(cv), mid = h / 2, ceil = .97;
  g.clearRect(0, 0, w, h);
  g.strokeStyle = '#3a414e'; g.setLineDash([3, 4]); g.beginPath(); g.moveTo(0, mid - ceil * mid * .9); g.lineTo(w, mid - ceil * mid * .9); g.moveTo(0, mid + ceil * mid * .9); g.lineTo(w, mid + ceil * mid * .9); g.stroke(); g.setLineDash([]);
  let peak = 0; g.beginPath();
  for (let x = 0; x < w; x++) { const v = d[Math.floor(x / w * d.length)]; peak = Math.max(peak, Math.abs(v)); const y = mid - v * mid * .9; x ? g.lineTo(x, y) : g.moveTo(x, y); }
  g.strokeStyle = peak > .95 && B.S.clip.mode != 'off' ? '#ff7a85' : B.ac(); g.lineWidth = 1.4; g.stroke();
}
let mixFr = 0;
B.on('frame', () => { if (!B.win.isOpen('mix') || !B.audio.ctx() || (B.cfg('meters') == 'light' && ++mixFr % 2)) return; drawSpec(); drawScope(); });
})();
