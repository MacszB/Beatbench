// Builds data/assistant-rules.txt: the assistant's system prompt (assistant.js RULES), with the few
// sentences that describe the browser version changed for the Windows app. ${...} parts become
// {{SOUND_COUNT}} and {{SOUND_CATALOG}}, filled in by the app. Each change must match exactly once,
// so a change in the web app's text is noticed here.
//   node tools/make-assistant-prompt.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const src = fs.readFileSync(path.join(root, 'reference/beatbench-web/assistant.js'), 'utf8');
const a = src.indexOf('const RULES = `'), b = src.indexOf('`;\n', a);
if (a < 0 || b < 0) throw new Error('RULES not found');
let t = src.slice(a + 'const RULES = `'.length, b);
// template literal: escapes and the two placeholders
t = t.replace(/\$\{B\.soundCount\(\)\}/g, '{{SOUND_COUNT}}').replace(/\$\{B\.soundCatalog\(\)\}/g, '{{SOUND_CATALOG}}');
if (/\$\{/.test(t)) throw new Error('an unknown ${...} in RULES: ' + t.match(/\$\{[^}]*\}/)[0]);
t = t.replace(/\\`/g, '`').replace(/\\\\/g, '\\');

const change = (from, to) => {
  const n = typeof from == 'string' ? t.split(from).length - 1 : (t.match(new RegExp(from.source, from.flags.includes('g') ? from.flags : from.flags + 'g')) || []).length;
  if (n != 1) throw new Error(`expected one match for ${from}, found ${n}`);
  t = t.replace(from, to);
};
change('a pattern-based music workstation that runs in the browser', 'a pattern-based music workstation for Windows (a desktop app)');
change(/Claude blocks the microphone for every page inside it, so there Record opens Record for real: Download Beatbench\.html,[^.]*?import the file\./,
  'Record uses the microphone picked under Mic in the vocal studio: the audio interface\'s own inputs, or any other microphone on the computer such as a headset.');
change(', and an optional browser noise filter while recording', '');
change('Takes are stored in this browser, so suggest saving important takes as MP3.', 'Takes are saved with the project.');
change("the user's own samples, kept in this browser", "the user's own samples, kept on this computer");
change('microphone, browser noise filter, ', 'microphone, ');
change('project menu to copy/load/start over', 'project menu to save, open or start over');
change('to an MP3 file at 320, 192 or 128 kbps, with an optional reverb tail; it opens a dialog where the user confirms the save.',
  'to an MP3 (320, 192 or 128 kbps), WAV or FLAC file, with an optional reverb tail; it asks where to save the file.');
change('export opens the MP3 export dialog', 'export opens the export menu');

fs.writeFileSync(path.join(root, 'data/assistant-rules.txt'), t.replace(/\r?\n/g, '\n'));
console.log('data/assistant-rules.txt:', t.length, 'characters');

// The built-in helper's where-is answers (assistant.js NAV): [regex source, tour steps, answer], to
// data/assistant-nav.json. The counts become {{SOUND_COUNT}} and {{CAT_COUNT}}.
const na = src.indexOf('const NAV = ['), nb = src.indexOf('];\nfunction keyFrom', na);
if (na < 0 || nb < 0) throw new Error('NAV not found');
const B = {soundCount:() => '{{SOUND_COUNT}}', CATS:{length:'{{CAT_COUNT}}'}};
const NAV = eval(src.slice(na + 'const NAV = '.length, nb + 1));
const nav = NAV.map(([re, steps, say]) => {
  if (re.flags) throw new Error('a NAV regex with flags: ' + re);
  return {re:re.source, steps, say};
});
const navSay = (reSrc, from, to) => {
  const e = nav.filter(x => x.say.includes(from) && (!reSrc || x.re.includes(reSrc)));
  if (e.length != 1) throw new Error(`expected one NAV answer with ${from}, found ${e.length}`);
  e[0].say = e[0].say.replace(from, to);
  return e[0];
};
// recording works in the desktop app: the mic is picked in the vocal studio
const rec = navSay('', "Claude blocks the microphone for every page inside it, so Record can't capture audio here.", '');
rec.say = 'Pick the microphone under Mic in the vocal studio (F8): the audio interface\'s own inputs, or another microphone on this computer such as a headset. The meter under Record shows whether sound comes in. If it stays still, check the cable, the interface\'s gain knob (and +48V for a condenser mic), or Windows\' microphone privacy setting.';
rec.steps = [{target:'voc-mic', text:'Pick where you sing: the audio interface\'s inputs or another microphone such as a headset.'}, {target:'voc-rec', text:'The meter under Record shows what comes in. Press Record to start.'}];
{
  // no demo vocal in the desktop app yet
  const st = nav.flatMap(x => x.steps).filter(st => st.text.includes(' The demo vocal lets you try everything first.'));
  if (st.length != 1) throw new Error('the demo vocal step: ' + st.length);
  st[0].text = st[0].text.replace(' The demo vocal lets you try everything first.', '');
}
navSay('', 'Your work saves automatically in this browser. The Project menu copies it out as text, loads a project back, or starts a new one.',
  'Your work saves automatically, with backups. The Project menu saves it as a file (Ctrl+S), opens one (Ctrl+O), exports it for the web app, or starts a new one.');
for (const x of nav) if (/browser\b(?! panel| on the left)/i.test(x.say) && !/browser's sound list|the browser has|in the browser on the left/i.test(x.say)) console.warn('NAV may still mention the browser version:', x.say.slice(0, 80));
fs.writeFileSync(path.join(root, 'data/assistant-nav.json'), JSON.stringify(nav, null, 1).replace(/\r?\n/g, '\n') + '\n');
console.log('data/assistant-nav.json:', nav.length, 'answers');
