/* Beatbench settings: the Settings window (the gear button, or Ctrl+,), and the look-related settings it applies.
   Settings live in B.L.cfg (this browser) with defaults in B.CFG0; B.cfg(key) reads one, B.setCfg(key, value) changes one. */
(() => {
const B = BB, $ = B.$, $$ = B.$$;

/* ---------- look ---------- */
const ACCENTS = {mint:['Mint', '#5fd6bd'], sky:['Sky', '#5fb4f0'], violet:['Violet', '#a78bfa'], orange:['Orange', '#f5a05b'], lime:['Lime', '#a3d95b']};
const accentHex = () => (ACCENTS[B.cfg('accent')] || ACCENTS.mint)[1];
// the accent colour for drawing on canvases: B.ac() is the colour, B.ac(.3) the same at 30% opacity
B.ac = a => { const h = accentHex(); if (a == null) return h; const n = parseInt(h.slice(1), 16); return `rgba(${n >> 16},${n >> 8 & 255},${n & 255},${a})`; };
function applyLook() {
  const r = document.documentElement;
  r.style.setProperty('--mint', accentHex());
  r.classList.toggle('nomo', !B.motion());
  B.applyNames();
}
applyLook();
try { matchMedia('(prefers-reduced-motion: reduce)').addEventListener('change', applyLook); } catch (e) {}
B.on('boot', applyLook);
B.on('cfg', k => {
  if (k == 'accent' || k == 'motion' || k == 'flats' || k == 'octave' || k == '*') { applyLook(); B.dirtyAll(); B.refreshCtls && B.refreshCtls(); B.browser && B.browser(); }
  if (k == 'flats' || k == 'octave' || k == '*') { B.views.voc && B.win.isOpen('voc') && B.views.voc.render(); }
});

/* ---------- what can be set ---------- */
const pct = v => Math.round(v * 100) + '%';
const IC = {
  ui:'<path d="M8 2.5a5.5 5.5 0 1 0 0 11c.9 0 1.2-.6.9-1.3-.3-.8.2-1.5 1-1.5h1.4A2.2 2.2 0 0 0 13.5 8 5.5 5.5 0 0 0 8 2.5z"/><circle cx="5.4" cy="7" r=".7"/><circle cx="7.6" cy="5" r=".7"/><circle cx="10.4" cy="5.8" r=".7"/>',
  audio:'<path d="M2.5 6.2h2.2L8 3.5v9L4.7 9.8H2.5z"/><path d="M10.4 5.6a3.4 3.4 0 0 1 0 4.8M12.2 3.8a6 6 0 0 1 0 8.4"/>',
  rec:'<rect x="5.6" y="1.8" width="4.8" height="7.4" rx="2.4"/><path d="M3.4 7.6a4.6 4.6 0 0 0 9.2 0M8 12.2v2.2"/>',
  edit:'<path d="M3 13l1-3.2L10.6 3.2a1.5 1.5 0 0 1 2.1 2.1L6.2 11.9z"/><path d="M9.6 4.2l2.2 2.2"/>',
  asst:'<path d="M8 1.8l1.4 3.6 3.6 1.4-3.6 1.4L8 11.8 6.6 8.2 3 6.8l3.6-1.4z"/><path d="M12.6 10.6l.6 1.5 1.5.6-1.5.6-.6 1.5-.6-1.5-1.5-.6 1.5-.6z"/>',
  exp:'<path d="M8 2.4v7.2M5.2 6.8L8 9.6l2.8-2.8"/><path d="M2.8 10.8v1.6c0 .7.6 1.2 1.2 1.2h8c.7 0 1.2-.5 1.2-1.2v-1.6"/>',
  store:'<ellipse cx="8" cy="4.2" rx="5" ry="1.8"/><path d="M3 4.2v7.6c0 1 2.2 1.8 5 1.8s5-.8 5-1.8V4.2M3 8c0 1 2.2 1.8 5 1.8s5-.8 5-1.8"/>',
  smp:'<path d="M1.5 8h1.6l1.2-3.4 1.6 7 1.7-9.2 1.7 10.4 1.6-7.6 1.3 4.6.9-1.8h1.4"/>',
  keys:'<rect x="1.8" y="4" width="12.4" height="8" rx="1.6"/><path d="M4.4 6.6h.1M6.8 6.6h.1M9.2 6.6h.1M11.6 6.6h.1M5.2 9.4h5.6"/>',
  about:'<circle cx="8" cy="8" r="5.8"/><path d="M8 7.2v3.6M8 5.1v.1"/>'
};
const SECS = [['ui', 'Interface'], ['audio', 'Audio'], ['rec', 'Recording'], ['smp', 'Samples'], ['edit', 'Editing'], ['asst', 'Assistant'], ['exp', 'Export'], ['store', 'Storage'], ['keys', 'Shortcuts'], ['about', 'About']];
// each setting: section, key (in B.L.cfg, or in B.L itself with L:true), label, help, and how it is set
const ITEMS = [
  {sec:'ui', k:'accent', label:'Accent colour', help:'Selections, switches that are on, the tuned pitch line and the start marker', type:'swatch'},
  {sec:'ui', k:'tips', label:'Help on hover', help:'Where the explanation of what is under the pointer shows up', type:'seg', opts:[['bar', 'Hint bar'], ['both', 'Hint bar and pop-ups'], ['pop', 'Pop-ups']]},
  {sec:'ui', k:'motion', label:'Animations', help:'Windows popping in, gliding scroll and fades. Automatic follows your system setting.', type:'seg', opts:[['auto', 'Automatic'], ['full', 'On'], ['reduce', 'Off']]},
  {sec:'ui', k:'time', label:'Position display', help:'What the display next to the tempo shows', type:'seg', opts:[['bars', 'Bar : beat : step'], ['clock', 'Minutes : seconds']]},
  {sec:'ui', k:'flats', label:'Note names', help:'How black keys are named in keys, scales and the piano roll', type:'seg', opts:[[false, 'Sharps (C#)'], [true, 'Flats (Db)']]},
  {sec:'ui', k:'octave', label:'Middle C is called', help:'Apps number octaves differently: FL Studio calls middle C "C5", most others "C4"', type:'seg', opts:[['c3', 'C3'], ['c4', 'C4'], ['c5', 'C5']]},
  {sec:'ui', k:'meters', label:'Meters and spectrum', help:'Light redraws them half as often, which helps slower computers', type:'seg', opts:[['smooth', 'Smooth'], ['light', 'Light']]},
  {sec:'ui', type:'note', text:'To make everything bigger or smaller, use your browser’s zoom: Ctrl and + or − (Cmd on a Mac).'},
  {sec:'audio', k:'engine', label:'Audio engine', help:'Responsive reacts fastest to what you play. Stable gives slower computers more room, so playback doesn’t crackle. Changing it restarts the audio.', type:'seg', opts:[['fast', 'Responsive'], ['normal', 'Balanced'], ['stable', 'Stable']]},
  {sec:'audio', k:'out', label:'Output device', help:'Where the sound goes. The list shows names once the browser has allowed a microphone.', type:'outputs'},
  {sec:'audio', k:'metroVol', label:'Metronome volume', help:'Also the count-in before recording', type:'range', min:0, max:1, step:.01, fmt:pct},
  {sec:'audio', k:'metroSound', label:'Metronome sound', type:'seg', opts:[['click', 'Click'], ['wood', 'Woodblock'], ['beep', 'Beep']], test:true},
  {sec:'audio', k:'metroAccent', label:'Accent the first beat of each bar', help:'A higher click on beat one', type:'toggle'},
  {sec:'audio', k:'audition', label:'Play sounds while editing', help:'Hear a channel when you pick it or click steps, and notes as you draw or move them', type:'toggle'},
  {sec:'audio', k:'bgPause', label:'Pause when Beatbench is hidden', help:'Stops playback when you switch to another tab or app (recording carries on)', type:'toggle'},
  {sec:'rec', k:'countIn', label:'Count-in length', help:'The Count-in switch in the vocal studio turns it on and off', type:'seg', opts:[[1, '1 bar'], [2, '2 bars']]},
  {sec:'rec', k:'recOffset', label:'Recording timing', help:'Beatbench allows for your sound card’s delay by itself. If takes still land late, move this left; if early, right.', type:'range', min:-150, max:150, step:1, fmt:v => +v == 0 ? 'Automatic' : `${v > 0 ? '+' : ''}${v} ms`},
  {sec:'rec', k:'monitorFx', label:'Monitor through the track’s effects', help:'With Monitor on, hear yourself through the compressor, de-esser and reverb. Off plays the bare microphone.', type:'toggle'},
  {sec:'rec', k:'vocMic', L:true, label:'Microphone', help:'Which input to record from', type:'mics'},
  {sec:'rec', k:'vocLiveNS', L:true, label:'Browser noise filter while recording', help:'The browser cleans the microphone live too. It can’t be undone and can smear long notes; noise cancel works on the take afterwards either way.', type:'toggle'},
  {sec:'rec', k:'newVocClean', label:'Noise cancel on new vocal tracks', type:'toggle'},
  {sec:'rec', k:'newVocPreset', label:'Preset for new vocal tracks', type:'presets'},
  {sec:'smp', k:'smpPreview', label:'Hear My sounds when you click them', help:'In the browser. Off: only Space, or the preview button in the sound picker, plays them.', type:'toggle'},
  {sec:'smp', k:'smpRoot', label:'Find the note of new samplers', help:'When a sound goes on a sampler channel, Beatbench listens for its note and sets the root note, so melodic samples play in tune. Drums and noises keep C4.', type:'toggle'},
  {sec:'smp', k:'smpSnap', L:true, label:'Markers snap to zero crossings', help:'Start, end, loop and slice markers you drag land where the wave crosses zero, so cuts never click', type:'toggle'},
  {sec:'smp', k:'smpMax', label:'Longest sound to import', help:'Longer files are skipped. Long sounds take more space in this browser.', type:'seg', opts:[[60, '1 minute'], [300, '5 minutes'], [600, '10 minutes']]},
  {sec:'smp', type:'libtools', label:'My sounds', words:'my sounds library samples folders backup restore export import file'},
  {sec:'edit', k:'knob', label:'Knob speed', help:'How far you drag for a full turn. Holding Shift always gives fine control.', type:'seg', opts:[['slow', 'Slow'], ['normal', 'Normal'], ['fast', 'Fast']]},
  {sec:'edit', k:'wheelKnobs', label:'Scroll wheel turns knobs', help:'Off lets the wheel scroll past knobs without changing them', type:'toggle'},
  {sec:'edit', k:'follow', L:true, label:'Follow the playhead', help:'The playlist and piano roll scroll along while the song plays', type:'toggle'},
  {sec:'edit', k:'patLen', label:'Length of new patterns', type:'seg', opts:[[16, '1 bar'], [32, '2 bars'], [64, '4 bars']]},
  {sec:'edit', k:'newBpm', label:'Tempo of new projects', type:'range', min:60, max:200, step:1, fmt:v => v + ' BPM'},
  {sec:'edit', k:'undo', label:'Undo steps', help:'More steps use more memory', type:'seg', opts:[[50, '50'], [100, '100'], [200, '200'], [500, '500']]},
  {sec:'asst', k:'research', L:true, label:'Web research', help:'Only with Claude, where web search is available: looks up artists and songs you mention', type:'seg', opts:[['auto', 'When useful'], ['always', 'Every message'], ['off', 'Off']]},
  {sec:'asst', k:'replyLen', label:'Answers', help:'How long the assistant’s replies are', type:'seg', opts:[['short', 'Short'], ['normal', 'Normal'], ['long', 'Detailed']]},
  {sec:'asst', k:'chips', label:'Show suggestion buttons', help:'The ideas above the message box', type:'toggle'},
  {sec:'exp', k:'expKbps', label:'MP3 quality', help:'Higher sounds better and makes bigger files', type:'seg', opts:[[320, '320 kbps'], [192, '192 kbps'], [128, '128 kbps']]},
  {sec:'exp', k:'expRate', label:'Sample rate', help:'44.1 kHz for music services and CDs, 48 kHz for video', type:'seg', opts:[[44100, '44.1 kHz'], [48000, '48 kHz']]},
  {sec:'exp', k:'expTail', label:'Let reverb and delay ring out at the end', type:'toggle'},
  {sec:'store', k:'bkEvery', label:'Automatic backups', help:'A copy of the project is kept while you work; restore one from Project', type:'seg', opts:[[1, 'Every minute'], [3, 'Every 3 min'], [10, 'Every 10 min'], [0, 'Off']]},
  {sec:'store', k:'bkKeep', label:'Backups to keep', type:'seg', opts:[[5, '5'], [10, '10'], [20, '20']]},
  {sec:'store', type:'storage', label:'Space used', words:'storage disk space free up clean audio takes delete'},
  {sec:'store', type:'resets', label:'Start over', words:'reset layout windows settings erase delete everything'},
  {sec:'keys', type:'keys', label:'Keyboard shortcuts', words:'shortcut key hotkey keyboard'},
  {sec:'about', type:'about', label:'About Beatbench', words:'version credits license offline computer'}
];
const getV = it => it.L ? (it.k == 'research' ? B.L.research || 'auto' : it.k == 'follow' ? B.L.follow !== false : it.k == 'smpSnap' ? B.L.smpSnap !== false : it.k == 'vocMic' ? B.L.vocMic || '' : !!B.L[it.k]) : B.cfg(it.k);
function setV(it, v) {
  if (it.L) { B.L[it.k] = v; B.saveL(); B.emit('cfg', it.k, v); if (it.k == 'follow') B.dirty('list', 'roll'); return; }
  B.setCfg(it.k, v);
  if (it.k == 'engine' && B.audio.restartEngine()) B.toast('Audio restarted with the new engine setting');
}

/* ---------- drawing the window ---------- */
const esc = B.esc, cur = {sec:'ui', q:''};
const row = (it, ctl) => `<div class="srow" data-it="${ITEMS.indexOf(it)}"><div><b>${esc(it.label)}</b>${it.help ? `<small>${esc(it.help)}</small>` : ''}</div>${ctl}</div>`;
const seg = (it, v) => `<span class="seg">${it.opts.map(([o, l], i) => `<button data-o="${i}" class="${String(o) == String(v) ? 'on' : ''}">${esc(l)}</button>`).join('')}</span>`;
const sw = (on, label) => `<button class="sw" role="switch" aria-checked="${!!on}" aria-label="${esc(label)}" data-sw="1"></button>`;
function ctlOf(it) {
  const v = getV(it);
  switch (it.type) {
    case 'swatch': return row(it, `<span class="sws">${Object.entries(ACCENTS).map(([k, [n, h]]) => `<button data-acc="${k}" class="${k == v ? 'on' : ''}" style="--c:${h}" aria-label="${n}" title="${n}"></button>`).join('')}</span>`);
    case 'seg': return row(it, it.test ? `<span class="sact">${seg(it, v)}<button class="tb sm" data-test="1">Test</button></span>` : seg(it, v));
    case 'toggle': return row(it, sw(v, it.label));
    case 'range': return row(it, `<span class="rng"><input type="range" min="${it.min}" max="${it.max}" step="${it.step}" value="${v}" aria-label="${esc(it.label)}"><output>${esc(it.fmt(v))}</output></span>`);
    case 'outputs': return B.audio.canPickOutput() ? row(it, `<select data-sel="1" aria-label="Output device"><option value="">System default</option></select>`) : '';
    case 'mics': return B.hosted() ? '' : row(it, `<select data-sel="1" aria-label="Microphone"><option value="">Default microphone</option></select>`);
    case 'presets': return row(it, `<select data-sel="1" aria-label="Preset for new vocal tracks">${['Tuning', 'Character', 'Effects', 'Harmony'].map(c => `<optgroup label="${c}">${(B.VOCAL_PRESETS || []).filter(p => p.cat == c).map(p => `<option${p.name == v ? ' selected' : ''}>${esc(p.name)}</option>`).join('')}</optgroup>`).join('')}${(B.L.vocPresets || []).length ? `<optgroup label="Your presets">${B.L.vocPresets.map(p => `<option${p.name == v ? ' selected' : ''}>${esc(p.name)}</option>`).join('')}</optgroup>` : ''}</select>`);
    case 'note': return `<p class="snote">${esc(it.text)}</p>`;
    case 'storage': return `<div class="srow" data-it="${ITEMS.indexOf(it)}"><div><b>Space used</b><small id="setStore">Measuring…</small><div class="sbar"><i id="setStoreBar" style="width:0"></i></div></div><span class="sact"><button class="tb sm" data-act="clean">Free up space</button></span></div>`;
    case 'resets': return `<div class="srow" style="display:block" data-it="${ITEMS.indexOf(it)}"><b>Start over</b><small>Put the windows back where they start, put every setting back to its default, or erase all of Beatbench’s data in this browser: projects, backups, recordings and settings.</small><div class="acts"><button class="tb sm" data-act="layout">Reset window layout</button><button class="tb sm" data-act="defaults">Reset all settings</button><button class="tb sm danger" data-act="erase">Erase everything…</button></div></div>`;
    case 'libtools': { const st = B.libStats(); return `<div class="srow" style="display:block" data-it="${ITEMS.indexOf(it)}"><b>My sounds</b><small>${st.items ? `${st.items} sound${st.items == 1 ? '' : 's'} in ${st.folders} folder${st.folders == 1 ? '' : 's'}, kept in this browser. A backup file keeps them safe and moves them to another browser or computer.` : 'Empty so far. Import audio files from the browser panel (My sounds, Import) or drop them on it.'}</small><div class="acts"><button class="tb sm" data-act="libsave"${st.items ? '' : ' disabled'}>Back up My sounds to a file</button><button class="tb sm" data-act="libload">Add sounds from a backup file…</button></div></div>`; }
    case 'keys': return keysHTML();
    case 'about': return aboutHTML();
  }
  return '';
}
const KEYS = [
  ['Everywhere', [[['Space'], 'Play or pause'], [['L'], 'Switch between pattern and song'], [['F5'], 'Playlist'], [['F6'], 'Channel rack'], [['F7'], 'Piano roll'], [['F8'], 'Vocal studio'], [['F9'], 'Mixer'], [['F2'], 'Rename the current pattern'],
    [['Ctrl', 'Z'], 'Undo'], [['Ctrl', 'Y'], 'Redo (also Ctrl Shift Z)'], [['Ctrl', ','], 'Settings'], [['Esc'], 'Close a menu or dialog, then clear the selection']]],
  ['Piano roll and playlist', [[['P'], 'Draw'], [['C'], 'Slice'], [['E'], 'Select'], [['F'], 'Fit everything in view'], [['+', '−'], 'Zoom in and out'], [['Ctrl', 'A'], 'Select all'], [['Ctrl', 'D'], 'Select none'],
    [['Ctrl', 'drag'], 'Box-select notes or clips (Ctrl Shift adds)'], [['Ctrl', 'click'], 'Add or remove one note or clip'], [['Shift', 'drag'], 'Drag a copy of the selection'], [['Alt', 'drag'], 'Move or resize without the grid'],
    [['Ctrl', 'C'], 'Copy (Ctrl X cuts)'], [['Ctrl', 'V'], 'Paste'], [['Ctrl', 'B'], 'Duplicate the selection after itself'], [['Delete'], 'Delete the selection'], [['Arrows'], 'Move the selection (Shift for an octave or a beat), or the view when nothing is selected'],
    [['Ctrl', 'Q'], 'Quantize notes (piano roll)'], [['Home', 'End'], 'Jump to the start or end'], [['Page Up', 'Page Down'], 'Scroll a screen up or down']]],
  ['Channel rack', [[['Ctrl', 'A'], 'Select every channel'], [['Ctrl', 'C'], 'Copy steps (Ctrl V pastes)'], [['Alt', '↑ ↓'], 'Move the selected channels'], [['Delete'], 'Delete the selected channels']]],
  ['Mouse', [[['Middle-drag'], 'Move the view (it glides when you let go)'], [['Ctrl', 'Scroll'], 'Zoom'], [['Alt', 'Scroll'], 'Taller or shorter rows'], [['Drag a knob'], 'Turn it; Shift for fine steps, double-click to reset'], [['Right-click'], 'More options on most things']]],
  ['Vocal studio', [[['Drag a note'], 'Move it up or down in the pitch graph'], [['Double-click a note'], 'Put it back'], [['Hold for original'], 'Hear the take as recorded while held']]],
  ['Sampler', [[['Enter'], 'Play the sample (again to stop)'], [['Scroll'], 'Zoom the waveform (Shift scrolls)'], [['F'], 'Show the whole sample'], [['Drag across the wave'], 'Pick the part that plays'], [['Double-click'], 'Add a slice (Chop on)'], [['Alt', 'click a key'], 'Make it the root note']]],
  ['My sounds', [[['Ctrl', 'click'], 'Pick several sounds'], [['Double-click'], 'Add a sound as a sampler channel'], [['F2'], 'Rename'], [['Delete'], 'Delete (Undo brings it back)'], [['Drag onto a folder'], 'Move sounds and folders']]]
];
const kbd = ks => ks.map(k => `<kbd>${esc(k)}</kbd>`).join('');
function keysHTML(filter) {
  const q = (filter || '').toLowerCase();
  const groups = KEYS.map(([g, list]) => [g, list.filter(([ks, d]) => !q || (g + ' ' + ks.join(' ') + ' ' + d).toLowerCase().includes(q))]).filter(([, l]) => l.length);
  return groups.map(([g, list]) => `<div class="srow" style="display:block"><b>${esc(g)}</b><dl class="keysx">${list.map(([ks, d]) => `<dt>${kbd(ks)}</dt><dd>${esc(d)}</dd>`).join('')}</dl></div>`).join('');
}
function aboutHTML() {
  return `<div class="srow" style="display:block"><b>Beatbench ${esc(B.VERSION)}</b><small>${B.hosted() ? 'Running inside Claude. Your projects and recordings are kept in this browser.' : 'The copy on your computer. Your projects and recordings are kept in this browser.'} Every sound is synthesized live, so nothing needs downloading.</small>
    <div class="acts">${B.hosted() ? '<button class="tb sm" data-act="offline">Beatbench for your computer…</button>' : ''}<button class="tb sm" data-act="help">Quick start</button></div></div>
    <div class="srow" style="display:block"><b>Credits</b><small>MP3 encoding by LAME through lamejs (lame.sourceforge.net), under the LGPL licence.</small></div>`;
}
const words = it => `${it.label || ''} ${it.help || ''} ${it.words || ''} ${it.text || ''} ${(it.opts || []).map(o => o[1]).join(' ')} ${SECS.find(s => s[0] == it.sec)[1]}`.toLowerCase();
function render() {
  $('#setNav').innerHTML = SECS.map(([k, n]) => `<button data-sec="${k}" class="${!cur.q && k == cur.sec ? 'on' : ''}"><svg viewBox="0 0 16 16" aria-hidden="true">${IC[k]}</svg>${esc(n)}</button>`).join('');
  const q = cur.q.trim().toLowerCase();
  let html = '';
  if (q) {
    for (const [k, n] of SECS) {
      const its = ITEMS.filter(it => it.sec == k && (k == 'keys' ? keysHTML(q) : words(it).includes(q)));
      if (!its.length) continue;
      html += `<h3>${esc(n)}</h3>` + its.map(it => it.type == 'keys' ? keysHTML(q) : ctlOf(it)).join('');
    }
    if (!html) html = `<p class="sempty">No setting matches “${esc(cur.q)}”.</p>`;
  } else html = `<h3>${esc(SECS.find(s => s[0] == cur.sec)[1])}</h3>` + ITEMS.filter(it => it.sec == cur.sec).map(ctlOf).join('');
  $('#setList').innerHTML = html;
  fillDynamic();
}
// lists that come from the browser: outputs and microphones
async function fillDynamic() {
  let devs = [];
  const want = $('#setList [data-it] select[aria-label="Output device"], #setList [data-it] select[aria-label="Microphone"]');
  if (want && navigator.mediaDevices && navigator.mediaDevices.enumerateDevices) { try { devs = await navigator.mediaDevices.enumerateDevices(); } catch (e) {} }
  const fill = (label, kind, none, v) => {
    const sel = $(`#setList select[aria-label="${label}"]`); if (!sel) return;
    const list = devs.filter(d => d.kind == kind && d.deviceId && d.deviceId != 'default' && d.deviceId != 'communications');
    sel.innerHTML = `<option value="">${none}</option>` + list.map((d, i) => `<option value="${esc(d.deviceId)}"${d.deviceId == v ? ' selected' : ''}>${esc(d.label || (kind == 'audioinput' ? 'Microphone ' : 'Output ') + (i + 1))}</option>`).join('');
  };
  fill('Output device', 'audiooutput', 'System default', B.cfg('out'));
  fill('Microphone', 'audioinput', 'Default microphone', B.L.vocMic || '');
  if ($('#setStore')) storageInfo();
}
async function storageInfo() {
  const el = $('#setStore'), bar = $('#setStoreBar'); if (!el) return;
  let used = 0, quota = 0; try { const e = await navigator.storage.estimate(); used = e.usage || 0; quota = e.quota || 0; } catch (e) {}
  let ls = 0; try { for (let i = 0; i < localStorage.length; i++) { const k = localStorage.key(i); if (k.startsWith('beatbench')) ls += (k.length + (localStorage.getItem(k) || '').length) * 2; } } catch (e) {}
  const mb = n => n >= 1e9 ? (n / 1e9).toFixed(1) + ' GB' : n >= 1e6 ? (n / 1e6).toFixed(1) + ' MB' : Math.max(1, Math.round(n / 1e3)) + ' KB';
  const takes = (B.S.takes || []).length, bks = B.backups().length, ns = B.libStats().items;
  el.textContent = `${used ? mb(Math.max(used, ls)) + (quota ? ` of ${mb(quota)} this browser allows` : '') : mb(ls)} · ${takes} vocal take${takes == 1 ? '' : 's'} in this project · ${ns} sound${ns == 1 ? '' : 's'} in My sounds · ${bks} backup${bks == 1 ? '' : 's'}`;
  if (bar) bar.style.width = quota ? Math.max(1, Math.min(100, used / quota * 100)) + '%' : '0';
}
B.openSettings = sec => { if (sec) cur.sec = sec; cur.q = ''; $('#setQ').value = ''; render(); $('#setOv').classList.add('on'); setTimeout(() => $('#setQ').focus({preventScroll:true}), 30); };
$('#setBtn').onclick = () => B.openSettings();
document.addEventListener('keydown', e => { if ((e.ctrlKey || e.metaKey) && e.key == ',' && !e.altKey) { e.preventDefault(); $('#setOv').classList.contains('on') ? $('#setOv').classList.remove('on') : B.openSettings(); } });

/* ---------- changing things ---------- */
const itemOf = el => ITEMS[+el.closest('[data-it]')?.dataset.it];
$('#setNav').addEventListener('click', e => { const b = e.target.closest('[data-sec]'); if (!b) return; cur.sec = b.dataset.sec; cur.q = ''; $('#setQ').value = ''; render(); $('#setList').scrollTop = 0; });
$('#setQ').addEventListener('input', e => { cur.q = e.target.value; render(); });
$('#setQ').addEventListener('keydown', e => { if (e.key == 'Escape' && cur.q) { e.preventDefault(); e.stopPropagation(); cur.q = ''; e.target.value = ''; render(); } });
let armT = 0;
$('#setList').addEventListener('click', async e => {
  const t = e.target;
  const acc = t.closest('[data-acc]'); if (acc) { B.setCfg('accent', acc.dataset.acc); render(); return; }
  const o = t.closest('[data-o]'); if (o) { const it = itemOf(o); setV(it, it.opts[+o.dataset.o][0]); render(); if (it.k == 'metroSound') testMetro(); return; }
  const s = t.closest('[data-sw]'); if (s) { const it = itemOf(s); setV(it, !getV(it)); render(); return; }
  if (t.closest('[data-test]')) { testMetro(); return; }
  const a = t.closest('[data-act]')?.dataset.act; if (!a) return;
  if (a == 'layout') { B.resetLayout(); B.toast('Windows are back where they start'); return; }
  if (a == 'defaults') { B.L.cfg = {}; B.saveL(); B.emit('cfg', '*'); B.audio.restartEngine(); render(); B.toast('Every setting is back to its default'); return; }
  if (a == 'help') { $('#setOv').classList.remove('on'); $('#helpOv').classList.add('on'); return; }
  if (a == 'offline') { $('#setOv').classList.remove('on'); B.recHelp && B.recHelp(); return; }
  if (a == 'libsave') { B.saveLibFile(); return; }
  if (a == 'libload') { $('#libRestore').click(); return; }
  if (a == 'clean') {
    const b = t.closest('[data-act]'); b.disabled = true;
    try {
      const r = await B.cleanAudio(), q = await B.cleanSamples(), mbs = ((r.bytes + q.bytes) / 1e6).toFixed(1);
      const what = [r.removed ? `${r.removed} recording${r.removed > 1 ? 's' : ''}` : '', q.removed ? `${q.removed} sample${q.removed > 1 ? 's' : ''}` : ''].filter(Boolean).join(' and ');
      B.toast(what ? `Freed ${mbs} MB: ${what} that no project, backup or My sounds uses` : 'Nothing to free: every stored recording and sample is still used');
    }
    catch (x) { B.toast('Could not tidy the stored recordings: ' + (x && x.message || x)); }
    b.disabled = false; storageInfo(); return;
  }
  if (a == 'erase') {
    const b = t.closest('[data-act]');
    if (!b.classList.contains('arm')) { b.classList.add('arm'); b.textContent = 'Click again to erase everything'; clearTimeout(armT); armT = setTimeout(() => { b.classList.remove('arm'); b.textContent = 'Erase everything…'; }, 4000); return; }
    B.erasing = true; B.audio.stop(); // nothing writes back before the reload
    try { Object.keys(localStorage).filter(k => k.startsWith('beatbench')).forEach(k => localStorage.removeItem(k)); } catch (x) {}
    try { indexedDB.deleteDatabase('beatbench-audio'); } catch (x) {}
    B.save = () => {}; B.saveL = () => {};
    b.textContent = 'Erasing…'; b.disabled = true;
    await B.eraseSamples();
    location.reload();
  }
});
$('#setList').addEventListener('input', e => {
  const r = e.target.closest('input[type=range]'); if (!r) return;
  const it = itemOf(r), v = +r.value; r.nextElementSibling.textContent = it.fmt(v); setV(it, v);
});
$('#setList').addEventListener('change', async e => {
  const sel = e.target.closest('select[data-sel]'); if (!sel) return;
  const it = itemOf(sel), v = sel.value;
  if (it.type == 'outputs') {
    try { await B.audio.setOutput(v); B.setCfg('out', v); B.toast(v ? `Sound goes to ${sel.selectedOptions[0].text}` : 'Sound goes to the system default'); }
    catch (x) { B.toast('This browser won’t switch the output here. Change it in your system’s sound settings.'); sel.value = B.cfg('out'); }
    return;
  }
  if (it.type == 'mics') { B.L.vocMic = v; B.saveL(); B.emit('cfg', 'vocMic', v); return; }
  setV(it, v);
});
// four bars' worth of beats at the current tempo, with the chosen sound
function testMetro() { const ac = B.audio.ensure(), beat = 60 / B.S.bpm, t0 = ac.currentTime + .08; for (let i = 0; i < 4; i++) B.audio.clickAt(t0 + i * beat, i == 0 && B.cfg('metroAccent')); }
B.on('cfg', k => { if (k == 'vocMic') { const m = $('#vocMic'); if (m) m.value = B.L.vocMic || ''; } });
})();
