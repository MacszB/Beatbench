/* Beatbench sound picker, browser sound folders, My sounds (your own samples, in your own folders), and changing a channel's sound */
(() => {
const B = BB, $ = B.$, $$ = B.$$;
const ov = $('#sndOv');

/* ---------- changing sounds ---------- */
let burstT = 0;
B.setSound = (ch, id, {hear = true, burst = false} = {}) => {
  const S = B.SOUNDS[id]; if (!S || !ch || ch.type == id || ch.type == 'vocal') return;
  if (burst) B.c1(); else B.commit();
  const old = B.SOUNDS[ch.type], was = ch.type == 'sampler' && ch.smp;
  if (was ? ch.name == ch.smp.name || /^Sampler( \d+)?$/.test(ch.name) : !old || ch.name == old.name) ch.name = S.name;
  ch.type = id; ch.color = S.color; delete ch.smp;
  B.audio.ensure(); B.audio.sync();
  if (hear && !B.audio.isPlaying()) B.audio.audition(ch);
  if (burst) { clearTimeout(burstT); burstT = setTimeout(() => { B.endGesture(); B.hintDefault(); }, 900); } else B.save();
  B.recent(id);
  B.dirty('rack', 'mix', 'roll', 'list', 'smp');
};
// flip to the previous or next sound in the same category, keeping the channel's notes and mix
B.stepSound = (ch, d) => {
  if (!ch || ch.type == 'vocal') return;
  const ids = B.catIds(B.sndCat(ch.type)); if (!ids.length) return;
  const i = Math.max(0, ids.indexOf(ch.type)), id = ids[(i + d + ids.length) % ids.length];
  B.setSound(ch, id, {burst:true});
  B.hint(`<b>${B.esc(B.SOUNDS[id].name)}</b> · ${B.esc(B.SOUNDS[id].cat)} ${ids.indexOf(id) + 1} of ${ids.length}`, true);
};
B.recent = id => { if (!B.L) return; const r = (B.L.recent || []).filter(x => x != id && B.SOUNDS[x]); r.unshift(id); B.L.recent = r.slice(0, 16); B.saveL(); };

/* ---------- My sounds: actions shared by the browser and the picker ---------- */
const L = B.lib;
const durT = s => !s ? '' : s < 1 ? Math.round(s * 1000) + ' ms' : s < 60 ? s.toFixed(1) + ' s' : Math.floor(s / 60) + ':' + String(Math.round(s % 60)).padStart(2, '0');
const lsel = new Set(); let anchor = null, importTo = null, renaming = null;
const libFile = $('#libFile'), libRestore = $('#libRestore');
B.libImport = folder => { importTo = folder || null; libFile.click(); };
libFile.onchange = async e => { const fs = [...e.target.files]; e.target.value = ''; if (!fs.length) return; const got = await B.importSamples(fs, importTo); if (got.length) { L.open(importTo, true); B.browser(); if (ov.classList.contains('on')) refresh(); } };
libRestore.onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) B.loadLibFile(f); };
const addItems = its => { its.forEach((it, i) => B.addSampler(it.sid, it.name, {quiet:i < its.length - 1})); if (its.length > 1) B.toast(`${its.length} sampler channels added`); };
function delItems(ids) {
  const n = L.deleteItems(ids); ids.forEach(id => lsel.delete(id));
  if (n) B.toastAct(`${n == 1 ? 'Sound' : n + ' sounds'} deleted from My sounds`, 'Undo', () => { L.undo(); B.toast('Brought back'); });
}
function delFolder(id) {
  const f = L.folder(id); if (!f) return;
  const n = L.deleteFolder(id);
  B.toastAct(`${f.name} deleted${n ? ` with ${n} sound${n == 1 ? '' : 's'}` : ''}`, 'Undo', () => { L.undo(); B.toast('Brought back'); });
}
const moveTo = (ids, folder) => { const n = L.moveItems(ids, folder); if (n) B.toast(`${n == 1 ? L.item(ids[0])?.name || 'Sound' : n + ' sounds'} moved to ${folder ? L.path(folder) : 'My sounds'}`); };
function moveMenu(ids, x, y) {
  B.menu(x, y, [{head:ids.length > 1 ? `Move ${ids.length} sounds to` : 'Move to'}, {label:'My sounds (the top)', act:() => moveTo(ids, null)},
    ...L.tree().map(({f}) => ({label:L.path(f.id), act:() => moveTo(ids, f.id)})),
    {sep:1}, {label:'A new folder…', act:() => { const f = L.newFolder(null); moveTo(ids, f.id); startRename('f', f.id); }}]);
}
function folderMoveMenu(fid, x, y) {
  const ok = L.tree().filter(({f}) => f.id != fid && !L.within(f.id, fid));
  B.menu(x, y, [{head:'Move folder to'}, {label:'My sounds (the top)', act:() => { if (L.moveFolder(fid, null)) B.toast('Folder moved'); }}, ...ok.map(({f}) => ({label:L.path(f.id), act:() => { if (L.moveFolder(fid, f.id)) B.toast('Folder moved'); }}))]);
}
B.libItemMenu = (ids, x, y) => {
  const its = ids.map(L.item).filter(Boolean); if (!its.length) return;
  const one = its.length == 1 ? its[0] : null, ch = B.selCh(), n = its.length;
  B.menu(x, y, [
    {head:one ? one.name : `${n} sounds`},
    {label:n > 1 ? `Add ${n} sampler channels` : 'Add to the channel rack', act:() => addItems(its)},
    ...(one && ch && ch.type != 'vocal' ? [{label:`Put it on ${ch.name}`, act:() => B.useLibItem(one, ch)}] : []),
    ...(one ? [{label:'Open in a new sampler', act:() => { const c = B.addSampler(one.sid, one.name, {quiet:true}); B.openSampler(c.id); }}] : []),
    {sep:1},
    ...(one ? [{label:'Rename', act:() => startRename('i', one.id)}, {label:'Duplicate', act:() => { const c = L.copyItem(one.id); if (c) B.toast(`${c.name} made`); }}] : []),
    {label:'Move to…', act:() => moveMenu(its.map(i => i.id), x, y)},
    {sep:1},
    {label:n > 1 ? `Delete ${n} sounds` : 'Delete', act:() => delItems(its.map(i => i.id))}
  ]);
};
B.libFolderMenu = (fid, x, y) => {
  if (!fid) {
    B.menu(x, y, [{head:'My sounds'}, {label:'Import sounds…', act:() => B.libImport(null)}, {label:'New folder', act:() => { const f = L.newFolder(null); startRename('f', f.id); }},
      {sep:1}, {label:'Back up My sounds to a file', act:() => B.saveLibFile()}, {label:'Add sounds from a backup file…', act:() => libRestore.click()},
      {sep:1}, {label:'Open every folder', act:() => { L.open(null, true); L.data().folders.forEach(f => L.open(f.id, true)); B.browser(); }}, {label:'Close every folder', act:() => { if (B.L) B.L.lopen = {'':1}; B.saveL(); B.browser(); }}]);
    return;
  }
  const f = L.folder(fid); if (!f) return; const n = L.count(fid);
  B.menu(x, y, [{head:f.name}, {label:'Import sounds here…', act:() => B.libImport(fid)}, {label:'New folder inside', act:() => { const g = L.newFolder(fid); startRename('f', g.id); }},
    {label:'Rename', act:() => startRename('f', fid)}, {label:'Move to…', act:() => folderMoveMenu(fid, x, y)},
    ...(n ? [{label:`Add its ${n} sound${n == 1 ? '' : 's'} to the channel rack`, act:() => addItems(L.deep(fid).slice(0, 32))}] : []),
    {sep:1}, {label:n ? `Delete the folder and its ${n} sound${n == 1 ? '' : 's'}` : 'Delete the folder', act:() => delFolder(fid)}]);
};
// rename in place: the name turns into a text box (Enter keeps it, Escape doesn't)
function startRename(kind, id) {
  renaming = {kind, id};
  if (kind == 'f') L.open(L.folder(id)?.parent, true);
  else { const it = L.item(id); if (it) L.open(it.folder, true); }
  B.browser(); if (ov.classList.contains('on')) refresh();
  const el = document.querySelector(`#bSounds [data-${kind == 'f' ? 'lf' : 'lib'}="${id}"] .t`) || document.querySelector(`#spList [data-sid="lib:${id}"] .t, #spCats [data-cat="__my:${id}"] .t`);
  if (!el) { renaming = null; return; }
  const cur = kind == 'f' ? L.folder(id)?.name : L.item(id)?.name; if (cur == null) { renaming = null; return; }
  el.innerHTML = `<input class="lren" value="${B.esc(cur)}" aria-label="New name" maxlength="${kind == 'f' ? 40 : 60}">`;
  const inp = el.firstChild; inp.focus(); inp.select();
  let done = false;
  const fin = ok => { if (done) return; done = true; renaming = null; const v = inp.value.trim(); if (ok && v && v != cur) { if (kind == 'f') L.renameFolder(id, v); else L.renameItem(id, v); } else { B.browser(); if (ov.classList.contains('on')) refresh(); } };
  inp.onkeydown = ev => { ev.stopPropagation(); if (ev.key == 'Enter') { ev.preventDefault(); fin(true); } if (ev.key == 'Escape') { ev.preventDefault(); fin(false); } };
  inp.onblur = () => fin(true);
  ['pointerdown', 'click', 'dblclick'].forEach(t => inp.addEventListener(t, ev => ev.stopPropagation()));
}
B.libRename = startRename;

/* ---------- picker dialog ---------- */
const st = {mode:'add', ch:null, cat:'Kicks', sel:null, q:'', list:[]};
const recentIds = () => (B.L.recent || []).filter(id => B.SOUNDS[id]);
const isLib = id => typeof id == 'string' && id.startsWith('lib:');
const libOf = id => isLib(id) ? L.item(id.slice(4)) : null;
const libCat = c => c == '__my' || String(c).startsWith('__my:');
const fOfCat = c => c && c.startsWith('__my:') ? c.slice(5) : null;
const folderIco = '<svg class="fi" viewBox="0 0 16 16" aria-hidden="true"><path d="M1.5 3.5h4.5l1.6 1.6h6.9v8h-13z"/></svg>';
const starIco = '<svg class="fi my" viewBox="0 0 16 16" aria-hidden="true"><path d="M8 1.4l1.9 4.1 4.5.5-3.4 3 1 4.4L8 11.2l-4 2.2 1-4.4-3.4-3 4.5-.5z"/></svg>';
function row(id, showCat) {
  const on = id == st.sel, verb = st.mode == 'add' ? 'Add' : st.mode == 'bounce' ? 'Sample' : 'Use';
  if (isLib(id)) {
    const it = libOf(id); if (!it) return '';
    return `<div class="sr li${on ? ' on' : ''}" data-sid="${id}" draggable="true" style="--c:${B.smpColor(it.name)}" role="option" aria-selected="${on}"><span class="dot"></span><span class="t">${B.esc(it.name)}<small>${durT(it.dur)}${it.chs == 2 ? ' · stereo' : ''}</small></span>${showCat || st.cat == '__my' ? `<span class="cg">${B.esc(it.folder ? L.path(it.folder) : 'My sounds')}</span>` : ''}<button class="tb xs" data-use="${id}" tabindex="-1">${verb}</button></div>`;
  }
  const s = B.SOUNDS[id];
  return `<div class="sr${on ? ' on' : ''}" data-sid="${id}" style="--c:${s.color}" role="option" aria-selected="${on}"><span class="dot"></span><span class="t">${B.esc(s.name)}<small>${B.esc(s.desc)}</small></span>${showCat ? `<span class="cg">${B.esc(s.cat)}</span>` : ''}<button class="tb xs" data-use="${id}" tabindex="-1">${verb}</button></div>`;
}
function cats() {
  const rec = recentIds(), search = !!st.q.trim(), my = st.mode != 'bounce';
  $('#spCats').innerHTML = (my ? `<button data-cat="__my" class="mycat${st.cat == '__my' && !search ? ' on' : ''}" style="--c:#f2b84b" data-h="Your own sounds: import audio files and sort them into folders. Drag a sound onto a folder to move it; right-click for more.">${starIco}<span class="t">My sounds</span><small>${L.count(null)}</small></button>` +
    L.tree().map(({f, d}) => `<button data-cat="__my:${f.id}" class="lfc${st.cat == '__my:' + f.id && !search ? ' on' : ''}" style="--c:#f2b84b;padding-left:${18 + d * 13}px">${folderIco}<span class="t">${B.esc(f.name)}</span><small>${L.count(f.id)}</small></button>`).join('') + '<hr>' : '') +
    (rec.length ? `<button data-cat="__recent" class="${st.cat == '__recent' && !search ? 'on' : ''}" style="--c:#dfe3ea"><i></i>Recent<small>${rec.length}</small></button>` : '') +
    B.CATS.map(c => `<button data-cat="${B.esc(c.name)}" class="${c.name == st.cat && !search ? 'on' : ''}" style="--c:${c.color}"><i></i>${B.esc(c.name)}<small>${B.catIds(c.name).length}</small></button>`).join('');
}
function list() {
  const q = st.q.trim(), my = libCat(st.cat) && !q;
  st.list = q ? [...(st.mode == 'bounce' ? [] : L.search(q, 60).map(it => 'lib:' + it.id)), ...B.searchSounds(q, 300)]
    : my ? L.deep(fOfCat(st.cat)).map(it => 'lib:' + it.id) : st.cat == '__recent' ? recentIds() : B.catIds(st.cat);
  if (!st.list.includes(st.sel)) st.sel = st.list[0] || null;
  const tools = my ? `<div class="splib"><b>${B.esc(fOfCat(st.cat) ? L.path(fOfCat(st.cat)) : 'My sounds')}</b><span class="sp"></span><button class="tb xs" data-la="import">Import sounds…</button><button class="tb xs" data-la="folder">New folder</button><button class="tb xs ic" data-la="more" aria-label="More for this folder">⋯</button></div>` : '';
  const empty = my ? `<div class="spe">${L.count(null) ? 'This folder is empty. Drag sounds onto it from the list on the left, or import some.' : 'Your own sounds live here: drop audio files on this window or press <b>Import sounds…</b>. Then make folders and drag sounds onto them to sort them.'}</div>`
    : `<div class="spe">No sounds match “${B.esc(q)}”. Try a kind of sound like kick, pad or bell, or a style like trap, house or lofi.</div>`;
  $('#spList').innerHTML = tools + (st.list.length ? st.list.map(id => row(id, !!q || st.cat == '__recent')).join('') : empty);
  $('#spList').scrollTop = 0;
  info(); reveal();
}
function info() {
  const it = libOf(st.sel), s = B.SOUNDS[st.sel];
  $('#spInfo').innerHTML = it ? `<b>${B.esc(it.name)}</b> · ${B.esc(it.folder ? L.path(it.folder) : 'My sounds')} · ${durT(it.dur)}${it.chs == 2 ? ' · stereo' : ''}` : s ? `<b>${B.esc(s.name)}</b> · ${B.esc(s.cat)} · ${B.esc(s.desc)}` : '';
  $('#spGo').disabled = !(it || s); $('#spPlay').disabled = !(it || s);
}
function reveal() { const el = $(`#spList [data-sid="${st.sel}"]`); if (el) el.scrollIntoView({block:'nearest'}); }
const hear = id => { const it = libOf(id); if (it) B.audio.previewSample(it.sid); else if (B.SOUNDS[id]) B.audio.preview(id); };
function select(id, h) {
  st.sel = id;
  $$('#spList .sr').forEach(r => { const on = r.dataset.sid == id; r.classList.toggle('on', on); r.setAttribute('aria-selected', on); });
  info(); reveal();
  if (h && id) hear(id);
}
function choose(id = st.sel) {
  const it = libOf(id);
  if (!it && (!id || !B.SOUNDS[id])) return;
  close();
  const ch = (st.mode == 'change' || st.mode == 'bounce') && B.chan(st.ch);
  if (st.mode == 'bounce') { if (!it) B.bounceInto(ch || null, id); return; }
  if (it) { if (ch) B.useLibItem(it, ch); else B.addSampler(it.sid, it.name); return; }
  if (ch) { B.setSound(ch, id); B.toast(`${ch.name} now plays ${B.SOUNDS[id].name}`); }
  else { B.addChannel(id); B.recent(id); }
}
function setCat(c) { st.cat = c; st.q = ''; $('#spQ').value = ''; st.sel = null; if (c != '__recent' && st.mode != 'bounce') { B.L.pcat = c; B.saveL(); } cats(); list(); }
const validCat = c => c == '__my' || (libCat(c) && L.folder(fOfCat(c))) || c == '__recent' || B.catIds(c).length;
function open(o = {}) {
  const ch = o.ch && o.ch.type != 'vocal' ? o.ch : null;
  st.mode = o.mode == 'bounce' ? 'bounce' : ch ? 'change' : 'add'; st.ch = ch && ch.id; st.q = o.q || '';
  st.sel = null; st.cat = null;
  if (st.mode == 'change' && ch.type == 'sampler') {
    const it = ch.smp.sid && L.bySid(ch.smp.sid);
    st.sel = it ? 'lib:' + it.id : null; st.cat = it && it.folder ? '__my:' + it.folder : '__my';
  } else if (st.mode == 'change') st.sel = ch.type;
  if (o.cat && validCat(o.cat) && !(st.mode == 'bounce' && libCat(o.cat))) st.cat = o.cat;
  if (!st.cat) st.cat = st.mode == 'change' ? B.sndCat(ch.type) : B.L.pcat && validCat(B.L.pcat) && !(st.mode == 'bounce' && libCat(B.L.pcat)) ? B.L.pcat : B.CATS[0].name;
  $('#spT').textContent = st.mode == 'bounce' ? `Sample a sound${ch ? ' · ' + ch.name : ''}` : ch ? `Change sound · ${ch.name}` : 'Add a sound';
  $('#spGo').textContent = st.mode == 'bounce' ? 'Sample it' : ch ? 'Use this sound' : 'Add to channel rack';
  $('#spQ').value = st.q; $('#spQ').placeholder = `Search ${B.soundCount()} sounds${L.count(null) && st.mode != 'bounce' ? ' and My sounds' : ''}`;
  cats(); list();
  ov.classList.add('on');
  setTimeout(() => { (st.q ? $('#spQ') : $('#spList')).focus({preventScroll:true}); reveal(); }, 30);
}
function close() { ov.classList.remove('on'); B.audio.stopPreview && B.audio.stopPreview(); }
function refresh() { const keep = st.sel; cats(); list(); if (st.list.includes(keep)) select(keep); }
B.pickSound = open;

$('#spCats').addEventListener('click', e => { const b = e.target.closest('[data-cat]'); if (b && !e.target.closest('.lren')) { setCat(b.dataset.cat); $('#spList').focus({preventScroll:true}); } });
$('#spCats').addEventListener('contextmenu', e => { const b = e.target.closest('[data-cat]'); if (!b || !libCat(b.dataset.cat)) return; e.preventDefault(); B.libFolderMenu(fOfCat(b.dataset.cat), e.clientX, e.clientY); });
$('#spList').addEventListener('click', e => {
  const la = e.target.closest('[data-la]'); if (la) { const f = fOfCat(st.cat); if (la.dataset.la == 'import') B.libImport(f); else if (la.dataset.la == 'folder') { const g = L.newFolder(f); st.cat = '__my:' + g.id; refresh(); startRename('f', g.id); } else { const r = la.getBoundingClientRect(); B.libFolderMenu(f, r.left, r.bottom + 4); } return; }
  const u = e.target.closest('[data-use]'); if (u) { choose(u.dataset.use); return; }
  const r = e.target.closest('[data-sid]'); if (r && !e.target.closest('.lren')) select(r.dataset.sid, true);
});
$('#spList').addEventListener('dblclick', e => { const r = e.target.closest('[data-sid]'); if (r && !e.target.closest('[data-use]') && !e.target.closest('.lren')) choose(r.dataset.sid); });
$('#spList').addEventListener('contextmenu', e => { const r = e.target.closest('[data-sid]'); if (!r || !isLib(r.dataset.sid)) return; e.preventDefault(); select(r.dataset.sid); B.libItemMenu([r.dataset.sid.slice(4)], e.clientX, e.clientY); });
// drag sounds onto a folder on the left to move them there; drop audio files anywhere on the dialog to import them
$('#spList').addEventListener('dragstart', e => { const r = e.target.closest('[data-sid]'); if (!r || !isLib(r.dataset.sid)) { e.preventDefault(); return; } e.dataTransfer.setData('text/bb-lib', r.dataset.sid.slice(4)); e.dataTransfer.effectAllowed = 'copyMove'; });
$('#spCats').addEventListener('dragover', e => { const b = e.target.closest('[data-cat]'); if (!b || !libCat(b.dataset.cat) || !e.dataTransfer.types.includes('text/bb-lib')) return; e.preventDefault(); e.dataTransfer.dropEffect = 'move'; $$('#spCats .drop').forEach(x => x != b && x.classList.remove('drop')); b.classList.add('drop'); });
$('#spCats').addEventListener('dragleave', e => { const b = e.target.closest('[data-cat]'); if (b && !b.contains(e.relatedTarget)) b.classList.remove('drop'); });
$('#spCats').addEventListener('drop', e => { const b = e.target.closest('[data-cat]'); $$('#spCats .drop').forEach(x => x.classList.remove('drop')); if (!b || !libCat(b.dataset.cat)) return; const ids = e.dataTransfer.getData('text/bb-lib'); if (!ids) return; e.preventDefault(); e.stopPropagation(); moveTo(ids.split(','), fOfCat(b.dataset.cat)); });
ov.addEventListener('dragover', e => { if (ov.classList.contains('on') && e.dataTransfer.types.includes('Files')) e.preventDefault(); });
ov.addEventListener('drop', async e => {
  if (!ov.classList.contains('on')) return;
  const fs = B.audioFiles(e.dataTransfer.files); if (!fs.length) return;
  e.preventDefault(); e.stopPropagation();
  const f = libCat(st.cat) ? fOfCat(st.cat) : null, got = await B.importSamples(fs, f);
  if (got.length) { st.cat = f ? '__my:' + f : '__my'; st.q = ''; $('#spQ').value = ''; cats(); list(); if (got[0].item) select('lib:' + got[0].item.id, true); }
});
$('#spQ').addEventListener('input', () => { st.q = $('#spQ').value; st.sel = null; cats(); list(); });
$('#spGo').onclick = () => choose();
$('#spPlay').onclick = () => st.sel && hear(st.sel);
$('#spRnd').onclick = () => { if (st.list.length) select(st.list[Math.floor(Math.random() * st.list.length)], true); };
ov.addEventListener('keydown', e => {
  if (!ov.classList.contains('on') || e.target.closest('.lren')) return;
  e.stopPropagation();
  const inQ = e.target == $('#spQ');
  if (e.key == 'Escape') { e.preventDefault(); close(); return; }
  if (e.key == 'ArrowDown' || e.key == 'ArrowUp' || e.key == 'PageDown' || e.key == 'PageUp') {
    e.preventDefault(); if (!st.list.length) return;
    const step = {ArrowDown:1, ArrowUp:-1, PageDown:8, PageUp:-8}[e.key], i = st.list.indexOf(st.sel);
    select(st.list[B.clamp(i + step, 0, st.list.length - 1)], $('#spAuto').checked); return;
  }
  if ((e.key == 'ArrowLeft' || e.key == 'ArrowRight') && !(inQ && $('#spQ').value)) {
    e.preventDefault();
    const Lc = [...(st.mode != 'bounce' ? ['__my', ...L.tree().map(({f}) => '__my:' + f.id)] : []), ...(recentIds().length ? ['__recent'] : []), ...B.CATS.map(c => c.name)];
    let i = Lc.indexOf(st.cat); if (i < 0) i = 0;
    setCat(Lc[(i + (e.key == 'ArrowRight' ? 1 : -1) + Lc.length) % Lc.length]); return;
  }
  if (e.key == 'Enter') { e.preventDefault(); choose(); return; }
  if (e.key == ' ' && !inQ) { e.preventDefault(); if (st.sel) hear(st.sel); return; }
  if (e.key == 'F2' && isLib(st.sel)) { e.preventDefault(); startRename('i', st.sel.slice(4)); return; }
  if (e.key == 'Delete' && isLib(st.sel) && !inQ) { e.preventDefault(); const i = st.list.indexOf(st.sel); delItems([st.sel.slice(4)]); st.sel = st.list[i + 1] || st.list[i - 1] || null; refresh(); return; }
  // typing anywhere in the dialog searches
  if (!inQ && e.key.length == 1 && !e.ctrlKey && !e.metaKey && !e.altKey) { $('#spQ').focus(); }
});
B.on('lib', () => { if (ov.classList.contains('on') && !renaming) refresh(); });

/* ---------- browser panel: My sounds, then the built-in sounds in folders by category ---------- */
const item = (id, withCat) => { const s = B.SOUNDS[id]; return `<div class="bi" draggable="true" data-snd="${id}" style="--c:${s.color}" data-h="Click to hear ${B.esc(s.name)}. Drag it onto the channel rack, or onto a channel to swap its sound. Press + to add it."><span class="dot"></span><span class="t">${B.esc(s.name)}<small>${B.esc(withCat ? s.cat + ' · ' + s.desc : s.desc)}</small></span><button class="tb" data-add="${id}" aria-label="Add ${B.esc(s.name)}">+</button></div>`; };
const chev = '<svg viewBox="0 0 16 16"><path d="m6 4 4 4-4 4"/></svg>';
const libRow = (it, d, withPath) => `<div class="bi li${lsel.has(it.id) ? ' on' : ''}" draggable="true" tabindex="0" data-lib="${it.id}" style="--c:${B.smpColor(it.name)};padding-left:${10 + d * 13}px" data-h="Click to hear ${B.esc(it.name)} (Ctrl-click picks several). Double-click or + adds it as a sampler channel; drag it onto the channel rack or a channel, or onto a folder to move it. Right-click for more."><span class="dot"></span><span class="t">${B.esc(it.name)}<small>${withPath ? B.esc(it.folder ? L.path(it.folder) : 'My sounds') + ' · ' : ''}${durT(it.dur)}</small></span><button class="tb" data-ladd="${it.id}" aria-label="Add ${B.esc(it.name)} as a sampler channel">+</button></div>`;
function libTree(parent, d) {
  let h = '';
  for (const f of L.folders(parent)) {
    const on = L.isOpen(f.id), n = L.count(f.id);
    h += `<div class="bcat lf${on ? ' open' : ''}" draggable="true" data-lf="${f.id}" role="button" tabindex="0" aria-expanded="${on}" style="--c:#f2b84b;padding-left:${8 + d * 13}px" data-h="${B.esc(f.name)}: ${n} sound${n == 1 ? '' : 's'}. Click to open or close it, drop sounds or audio files on it, drag it into another folder. Right-click for more.">${chev}${folderIco}<span class="t">${B.esc(f.name)}</span><small>${n}</small></div>`;
    if (on) h += libTree(f.id, d + 1);
  }
  for (const it of L.items(parent)) h += libRow(it, d, false);
  return h;
}
function mySounds(q) {
  if (q) {
    const hits = L.search(q, 30); if (!hits.length) return '';
    return `<div class="bsub">My sounds</div>${hits.map(it => libRow(it, 0, true)).join('')}<div class="bsub">Built in</div>`;
  }
  const on = L.isOpen(null), n = L.count(null);
  return `<div class="bcat my${on ? ' open' : ''}" data-lf="" role="button" tabindex="0" aria-expanded="${on}" style="--c:#f2b84b" data-g="browser-my" data-h="My sounds: your own samples. Import audio files or drop them here, make folders and drag sounds between them. Right-click for more.">${chev}${starIco}<span class="t">My sounds</span><small>${n}</small></div>` +
    (on ? `<div class="lact"><button class="tb xs" data-la="import" data-h="Bring in audio files from your computer (WAV, MP3, OGG, FLAC, M4A). You can also drop them here.">Import…</button><button class="tb xs" data-la="folder" data-h="Make a folder to sort your sounds into">New folder</button><button class="tb xs ic" data-la="more" aria-label="More" data-h="Back up My sounds, restore a backup, open or close every folder">⋯</button></div>` +
      (n || L.data().folders.length ? libTree(null, 1) : `<div class="bsub lhint">Drop audio files here or press Import. Make folders and drag sounds into them to keep things tidy.</div>`) : '');
}
B.soundTree = q => {
  if (q) {
    const ids = B.searchSounds(q, 500), my = mySounds(q);
    if (!ids.length && !my) return '<div class="bsub">No matching sounds</div>';
    return my + ids.slice(0, 60).map(id => item(id, true)).join('') + (ids.length > 60 ? `<button class="tb xs bmore" data-pickq="${B.esc(q)}">See all ${ids.length} matches</button>` : '');
  }
  const open = new Set(B.L.bopen || []);
  return mySounds('') + B.CATS.map(c => {
    const ids = B.catIds(c.name), on = open.has(c.name);
    return `<div class="bcat${on ? ' open' : ''}" data-bcat="${B.esc(c.name)}" style="--c:${c.color}" role="button" tabindex="0" aria-expanded="${on}" data-h="${on ? 'Close' : 'Open'} ${B.esc(c.name)}: ${ids.length} sounds">${chev}<span class="dot"></span><span class="t">${B.esc(c.name)}</span><small>${ids.length}</small></div>${on ? `<div class="bcl">${ids.map(id => item(id)).join('')}</div>` : ''}`;
  }).join('');
};
const toggleCat = name => { const s = new Set(B.L.bopen || []); s.has(name) ? s.delete(name) : s.add(name); B.L.bopen = [...s]; B.saveL(); B.browser(); };
const visibleLib = () => $$('#bSounds [data-lib]').map(el => el.dataset.lib);
const paintSel = () => $$('#bSounds [data-lib]').forEach(el => el.classList.toggle('on', lsel.has(el.dataset.lib)));
$('#bSounds').addEventListener('click', e => {
  if (e.target.closest('.lren')) return;
  const c = e.target.closest('[data-bcat]'); if (c) { e.stopPropagation(); toggleCat(c.dataset.bcat); return; }
  const m = e.target.closest('[data-pickq]'); if (m) { e.stopPropagation(); open({q:m.dataset.pickq}); return; }
  const la = e.target.closest('[data-la]'); if (la) { e.stopPropagation(); if (la.dataset.la == 'import') B.libImport(null); else if (la.dataset.la == 'folder') { const f = L.newFolder(null); startRename('f', f.id); } else { const r = la.getBoundingClientRect(); B.libFolderMenu(null, r.left, r.bottom + 4); } return; }
  const ad = e.target.closest('[data-ladd]'); if (ad) { e.stopPropagation(); const it = L.item(ad.dataset.ladd); if (it) B.addSampler(it.sid, it.name); return; }
  const f = e.target.closest('[data-lf]'); if (f) { e.stopPropagation(); L.open(f.dataset.lf || null); B.browser(); $(`#bSounds [data-lf="${f.dataset.lf}"]`)?.focus({preventScroll:true}); return; }
  const r = e.target.closest('[data-lib]');
  if (r) {
    e.stopPropagation();
    const id = r.dataset.lib;
    if (e.ctrlKey || e.metaKey) { lsel.has(id) ? lsel.delete(id) : lsel.add(id); anchor = id; paintSel(); return; }
    if (e.shiftKey && anchor) { const v = visibleLib(), a = v.indexOf(anchor), b = v.indexOf(id); if (a >= 0 && b >= 0) { lsel.clear(); v.slice(Math.min(a, b), Math.max(a, b) + 1).forEach(x => lsel.add(x)); paintSel(); return; } }
    lsel.clear(); lsel.add(id); anchor = id; paintSel();
    const it = L.item(id); if (it && B.cfg('smpPreview')) B.audio.previewSample(it.sid);
  }
});
$('#bSounds').addEventListener('dblclick', e => { const r = e.target.closest('[data-lib]'); if (!r || e.target.closest('[data-ladd]') || e.target.closest('.lren')) return; const it = L.item(r.dataset.lib); if (it) B.addSampler(it.sid, it.name); });
$('#bSounds').addEventListener('contextmenu', e => {
  const r = e.target.closest('[data-lib]'), f = e.target.closest('[data-lf]');
  if (r) { e.preventDefault(); e.stopPropagation(); const id = r.dataset.lib; if (!lsel.has(id)) { lsel.clear(); lsel.add(id); anchor = id; paintSel(); } B.libItemMenu([...lsel], e.clientX, e.clientY); return; }
  if (f) { e.preventDefault(); e.stopPropagation(); B.libFolderMenu(f.dataset.lf || null, e.clientX, e.clientY); }
});
$('#bSounds').addEventListener('keydown', e => {
  if (e.target.closest('.lren')) return;
  const c = e.target.closest('[data-bcat]'); if (c && (e.key == 'Enter' || e.key == ' ')) { e.preventDefault(); toggleCat(c.dataset.bcat); $(`#bSounds [data-bcat="${CSS.escape(c.dataset.bcat)}"]`)?.focus(); return; }
  const f = e.target.closest('[data-lf]');
  if (f && (e.key == 'Enter' || e.key == ' ')) { e.preventDefault(); L.open(f.dataset.lf || null); B.browser(); $(`#bSounds [data-lf="${f.dataset.lf}"]`)?.focus(); return; }
  if (f && f.dataset.lf && e.key == 'F2') { e.preventDefault(); e.stopPropagation(); startRename('f', f.dataset.lf); return; }
  if (f && f.dataset.lf && e.key == 'Delete') { e.preventDefault(); e.stopPropagation(); delFolder(f.dataset.lf); return; }
  const r = e.target.closest('[data-lib]'); if (!r) return;
  const id = r.dataset.lib;
  if (e.key == 'Enter') { e.preventDefault(); const it = L.item(id); if (it) B.addSampler(it.sid, it.name); }
  else if (e.key == ' ') { e.preventDefault(); e.stopPropagation(); const it = L.item(id); if (it) B.audio.previewSample(it.sid); }
  else if (e.key == 'F2') { e.preventDefault(); e.stopPropagation(); startRename('i', id); }
  else if (e.key == 'Delete' || e.key == 'Backspace') { e.preventDefault(); e.stopPropagation(); delItems(lsel.has(id) ? [...lsel] : [id]); }
  else if (e.key == 'ArrowDown' || e.key == 'ArrowUp') { e.preventDefault(); const v = $$('#bSounds [data-lib], #bSounds [data-lf]'), i = v.indexOf(r), nx = v[i + (e.key == 'ArrowDown' ? 1 : -1)]; if (nx) { nx.focus(); if (nx.dataset.lib) { lsel.clear(); lsel.add(nx.dataset.lib); anchor = nx.dataset.lib; paintSel(); const it = L.item(nx.dataset.lib); if (it && B.cfg('smpPreview')) B.audio.previewSample(it.sid); } } }
});
// dragging: sounds onto folders (move) or the channel rack (add); folders into folders; audio files in from your computer
$('#bSounds').addEventListener('dragstart', e => {
  const r = e.target.closest('[data-lib]'), f = e.target.closest('[data-lf]');
  if (r) { const id = r.dataset.lib; if (!lsel.has(id)) { lsel.clear(); lsel.add(id); anchor = id; paintSel(); } e.dataTransfer.setData('text/bb-lib', [...lsel].join(',')); e.stopPropagation(); e.dataTransfer.effectAllowed = 'copyMove'; return; }
  if (f && f.dataset.lf) { e.dataTransfer.setData('text/bb-libf', f.dataset.lf); e.stopPropagation(); e.dataTransfer.effectAllowed = 'move'; }
});
const dropTarget = e => { const f = e.target.closest('[data-lf]'); if (f) return f; const r = e.target.closest('[data-lib]'); if (r) { const it = L.item(r.dataset.lib); return it ? ($(`#bSounds [data-lf="${it.folder || ''}"]`) || $('#bSounds [data-lf=""]')) : null; } return e.target.closest('.lact, .lhint') ? $('#bSounds [data-lf=""]') : null; };
const clearLDrop = () => $$('#bSounds .drop').forEach(x => x.classList.remove('drop'));
$('#bSounds').addEventListener('dragover', e => {
  const ty = e.dataTransfer.types; if (!ty.includes('text/bb-lib') && !ty.includes('text/bb-libf') && !ty.includes('Files')) return;
  const t = dropTarget(e); clearLDrop(); if (!t) return;
  e.preventDefault(); e.dataTransfer.dropEffect = ty.includes('Files') ? 'copy' : 'move'; t.classList.add('drop');
});
$('#bSounds').addEventListener('dragleave', e => { if (!e.relatedTarget || !$('#bSounds').contains(e.relatedTarget)) clearLDrop(); });
$('#bSounds').addEventListener('drop', async e => {
  const t = dropTarget(e); clearLDrop(); if (!t) return;
  const to = t.dataset.lf || null, ids = e.dataTransfer.getData('text/bb-lib'), fid = e.dataTransfer.getData('text/bb-libf');
  e.preventDefault(); e.stopPropagation();
  if (ids) { moveTo(ids.split(','), to); return; }
  if (fid) { if (fid == to || (to && L.within(to, fid))) { B.toast("A folder can't go inside itself"); return; } if (L.moveFolder(fid, to)) B.toast(`${L.folder(fid).name} moved to ${to ? L.path(to) : 'My sounds'}`); return; }
  const fs = B.audioFiles(e.dataTransfer.files);
  if (fs.length) await B.importSamples(fs, to);
  else if (e.dataTransfer.files.length) B.toast("Those aren't audio files. Try WAV, MP3, OGG, FLAC or M4A.");
});
B.on('lib', () => { if (!renaming) B.browser(); });
$('#bPick').addEventListener('click', e => { e.stopPropagation(); open(); });
// audio files dropped where nothing takes them: don't let the browser open the file and leave Beatbench
document.addEventListener('dragover', e => { if (e.dataTransfer && e.dataTransfer.types.includes('Files') && !e.defaultPrevented) { e.preventDefault(); e.dataTransfer.dropEffect = 'none'; } });
document.addEventListener('drop', e => { if (e.dataTransfer && e.dataTransfer.files.length && !e.defaultPrevented && !(B.midiFiles && B.midiFiles(e.dataTransfer.files).length)) { e.preventDefault(); if (B.audioFiles(e.dataTransfer.files).length) B.toast('Drop audio on My sounds in the browser, the channel rack, the sampler, the playlist or the vocal studio'); } });
})();
