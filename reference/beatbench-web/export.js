/* Beatbench export: render offline, encode MP3 with lamejs (LGPL, loaded on demand), offer the download */
(() => {
const B = BB, $ = B.$;
let dl = null, lastBlob = null, lastName = '', busy = false, url = null, what = 'song', nameTouched = false;

// on someone's own computer (the offline copy) the browser saves files itself
const plainSave = {save:async ({filename, data}) => {
  const url = URL.createObjectURL(data instanceof Blob ? data : new Blob([data])), a = document.createElement('a');
  a.href = url; a.download = filename; a.style.display = 'none'; document.body.append(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 60000);
  return {status:'saved'};
}};
B.on('boot', () => {
  if (!B.hosted()) { dl = plainSave; return; }
  Promise.resolve(window.claude.use('downloads')).then(d => { dl = d || null; }).catch(() => { dl = null; });
});

let lameP = null;
function loadLame() {
  if (window.lamejs) return Promise.resolve();
  return lameP = lameP || new Promise((res, rej) => {
    const s = document.createElement('script');
    s.src = 'vendor/lame.min.js';
    s.onload = () => window.lamejs ? res() : rej(new Error('the MP3 encoder did not start'));
    s.onerror = () => { lameP = null; rej(new Error('the MP3 encoder could not be loaded')); };
    document.head.append(s);
  });
}
async function encode(buffer, kbps, onProgress) {
  const enc = new window.lamejs.Mp3Encoder(2, buffer.sampleRate, kbps);
  const L = buffer.getChannelData(0), R = buffer.getChannelData(1), n = L.length, block = 1152;
  const l16 = new Int16Array(block), r16 = new Int16Array(block), out = [];
  // keep a little headroom so the MP3 never clips: only turns the file down if its peak is above -0.2 dB
  let peak = 0;
  for (let i = 0; i < n; i++) { const a = Math.abs(L[i]), b = Math.abs(R[i]); if (a > peak) peak = a; if (b > peak) peak = b; }
  const gain = peak > .977 ? .977 / peak : 1;
  const to16 = v => { v *= gain; v = v < -1 ? -1 : v > 1 ? 1 : v; return v < 0 ? v * 32768 : v * 32767; };
  for (let i = 0, k = 0; i < n; i += block, k++) {
    const m = Math.min(block, n - i);
    for (let j = 0; j < m; j++) { l16[j] = to16(L[i + j]); r16[j] = to16(R[i + j]); }
    const chunk = enc.encodeBuffer(m < block ? l16.subarray(0, m) : l16, m < block ? r16.subarray(0, m) : r16);
    if (chunk.length) out.push(new Uint8Array(chunk));
    if (k % 120 == 0) { onProgress(i / n); await new Promise(r => setTimeout(r, 0)); }
  }
  const end = enc.flush();
  if (end.length) out.push(new Uint8Array(end));
  onProgress(1);
  return new Blob(out, {type:'audio/mpeg'});
}

/* dialog */
const reps = () => +$('#expRep').value;
const seconds = () => { const {a, b} = B.audio.renderRange(what, reps()); return (b - a) * 60 / B.S.bpm / 4 + ($('#expTail').checked ? 3 : .4); };
const mmss = s => { s = Math.round(s); return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`; };
function summary() {
  const s = seconds(), kb = +$('#expQ').value;
  $('#expSum').textContent = `Length ${mmss(s)} · about ${(s * kb / 8 / 1000).toFixed(1)} MB · ${B.S.bpm} BPM`;
}
function defaultName() {
  const d = new Date(), p = n => String(n).padStart(2, '0'), day = `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())}`;
  return what == 'pattern' ? `${B.curPat().name} ${day}` : what == 'loop' ? `Beatbench loop ${day}` : `Beatbench song ${day}`;
}
function fileName() {
  let n = $('#expName').value.trim().replace(/\.mp3$/i, '').replace(/[^\p{L}\p{N} ._-]+/gu, ' ').replace(/\s+/g, ' ').trim();
  return (n || defaultName()) + '.mp3';
}
function setWhat(w) {
  what = w;
  document.querySelectorAll('#expWhat [data-w]').forEach(b => b.classList.toggle('on', b.dataset.w == w));
  $('#expRepRow').hidden = w != 'pattern';
  if (!nameTouched) $('#expName').value = defaultName();
  summary();
}
function prog(f, text) {
  $('#expProg').hidden = false;
  if (f != null) $('#expBar').style.width = Math.round(f * 100) + '%';
  $('#expMsg').textContent = text;
}
const msg = t => { $('#expMsg').textContent = t; };
B.openExport = () => {
  const loopBtn = $('#expWhat [data-w="loop"]');
  loopBtn.disabled = !B.S.loop;
  loopBtn.title = B.S.loop ? '' : 'Drag across the playlist ruler to set a loop range first';
  nameTouched = false;
  // quality and the ending start from Settings (changing them here changes the setting too)
  $('#expQ').value = String(B.cfg('expKbps')); $('#expTail').checked = !!B.cfg('expTail');
  setWhat(what == 'loop' && !B.S.loop ? 'song' : what);
  $('#expProg').hidden = !lastBlob; $('#expSave').hidden = true;
  $('#expOv').classList.add('on');
};
$('#expBtn').onclick = () => B.openExport();
$('#expWhat').addEventListener('click', e => { const b = e.target.closest('[data-w]'); if (b && !b.disabled && !busy) setWhat(b.dataset.w); });
['#expQ', '#expTail', '#expRep'].forEach(s => $(s).addEventListener('change', summary));
$('#expQ').addEventListener('change', () => B.setCfg('expKbps', +$('#expQ').value));
$('#expTail').addEventListener('change', () => B.setCfg('expTail', $('#expTail').checked));
$('#expName').addEventListener('input', () => { nameTouched = true; });
$('#expGo').onclick = run;
$('#expSave').onclick = () => save();

async function run() {
  if (busy) return;
  busy = true; $('#expGo').disabled = true; $('#expSave').hidden = true;
  try {
    B.audio.stop();
    prog(0, 'Rendering audio…');
    const {buffer} = await B.audio.render({what, repeats:reps(), tail:$('#expTail').checked, sampleRate:+B.cfg('expRate') || 44100, onProgress:f => prog(f * .55, `Rendering audio… ${Math.round(f * 100)}%`)});
    prog(.55, 'Loading the MP3 encoder…');
    await loadLame();
    const blob = await encode(buffer, +$('#expQ').value, f => prog(.55 + f * .45, `Encoding MP3… ${Math.round(f * 100)}%`));
    lastBlob = blob; lastName = fileName();
    if (url) URL.revokeObjectURL(url);
    url = URL.createObjectURL(blob);
    const au = $('#expAudio'); au.src = url; au.hidden = false;
    prog(1, `Ready: ${lastName} · ${(blob.size / 1e6).toFixed(1)} MB`);
    await save();
  } catch (e) {
    prog(null, 'Export failed: ' + (e && e.message ? e.message : String(e)) + '. Try again, or pick a shorter range.');
  } finally {
    busy = false; $('#expGo').disabled = false;
  }
}
const OFF = ['unavailable', 'not_granted', 'capability_disabled', 'capability_removed'];
// shared with the vocal studio: MP3 encoding and saving a file
B.mp3 = async (buffer, kbps = 192, onProgress = () => {}) => { await loadLame(); return encode(buffer, kbps, onProgress); };
B.saveFile = async (filename, data) => {
  if (!dl) return {ok:false, msg:"Saving files isn't available in this view."};
  try { await dl.save({filename, data}); return {ok:true}; }
  catch (e) {
    const c = e && e.code;
    if (OFF.includes(c) || c == 'host_unavailable') dl = null;
    return {ok:false, code:c, msg:{declined:'Saving was cancelled.', rate_limited:'A save prompt is already open. Try again in a moment.', host_unavailable:"This app can't save files. Open Beatbench in a browser or on a computer to save it.", rejected_extension:"This view can't save that kind of file.", extension_not_enabled:"This view can't save that kind of file.", too_large:'That file is too large to save here.'}[c] || "Saving files isn't available in this view."};
  }
};
async function save() {
  if (!lastBlob) return;
  if (!dl) { msg(`Saving files isn't available in this view, but you can play the export above (${(lastBlob.size / 1e6).toFixed(1)} MB).`); return; }
  try {
    await dl.save({filename:lastName, data:lastBlob});
    msg(`Saved ${lastName}`);
    B.toast('MP3 saved');
  } catch (e) {
    const c = e && e.code;
    const text = {
      declined:'Saving was cancelled. Choose Save again whenever you are ready.',
      rate_limited:'A save prompt is already open. Try again in a moment.',
      rejected_extension:"MP3 files can't be saved from this view.",
      extension_not_enabled:"MP3 files can't be saved from this view.",
      too_large:'The file is too large to save here. Try 128 kbps or a shorter range.',
      host_unavailable:"This app can't save files. Open Beatbench in a browser or on a computer to save the MP3."
    }[c] || "Saving files isn't available in this view, but you can play the export above.";
    msg(text);
    $('#expSave').hidden = !(c == 'declined' || c == 'rate_limited');
    if (OFF.includes(c) || c == 'host_unavailable') dl = null;
  }
}
})();
