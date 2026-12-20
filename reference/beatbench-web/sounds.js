/* Beatbench sound library. Every sound is synthesized on the fly by an engine in audio.js, so the
   whole library costs no downloads. Entry: category, engine, parameters, short description, search tags. */
(() => {
const B = BB, SND = B.SOUNDS;

B.CATS = [
  {name:'Kicks', color:'#f0717d', kind:'drum', noun:'Kick'},
  {name:'808s', color:'#ff8f6b', kind:'synth', noun:'808', root:36},
  {name:'Snares', color:'#f3a65f', kind:'drum', noun:'Snare'},
  {name:'Claps', color:'#e9cf6a', kind:'drum', noun:'Clap'},
  {name:'Rims & Snaps', color:'#d9b8f2', kind:'drum'},
  {name:'Hats', color:'#93d89a', kind:'drum', noun:'Hat'},
  {name:'Open Hats', color:'#5ccfb2', kind:'drum', noun:'Open Hat'},
  {name:'Cymbals', color:'#7fd3e6', kind:'drum'},
  {name:'Toms', color:'#6fb6f0', kind:'drum', noun:'Tom'},
  {name:'Percussion', color:'#b7d76f', kind:'drum'},
  {name:'Bass', color:'#8193f5', kind:'synth', noun:'Bass', root:36},
  {name:'Leads', color:'#cf86ec', kind:'synth', noun:'Lead', root:72},
  {name:'Pads', color:'#6fd3e2', kind:'synth', noun:'Pad', root:60},
  {name:'Keys', color:'#f2b38a', kind:'synth', root:60},
  {name:'Plucks', color:'#f08fb5', kind:'synth', noun:'Pluck', root:60},
  {name:'Mallets & Bells', color:'#f5d38a', kind:'synth', root:72},
  {name:'Strings & Brass', color:'#e8a3a3', kind:'synth', root:60},
  {name:'Chords & Stabs', color:'#a9b4ff', kind:'synth', root:60},
  {name:'Vox', color:'#f7a3d6', kind:'synth', root:60},
  {name:'FX', color:'#9fe3a8', kind:'drum'}
];
const CAT = {}; B.CATS.forEach((c, i) => { c.i = i; CAT[c.name] = c; });

/* the original 14 sounds keep their ids and engines, so older projects sound exactly the same */
const LEG = {kick:['Kicks', 'basic punchy'], snare:['Snares', 'basic'], clap:['Claps', 'basic'], rim:['Rims & Snaps', 'basic rimshot'],
  hat:['Hats', 'basic closed'], openhat:['Open Hats', 'basic'], shaker:['Percussion', 'basic shaker'], tom:['Toms', 'basic'],
  bass:['Bass', 'basic saw'], sub:['Bass', 'basic sine sub'], lead:['Leads', 'basic saw'], pluck:['Plucks', 'basic'],
  keys:['Keys', 'basic electric piano ep'], pad:['Pads', 'basic warm']};
let ord = 0;
Object.entries(LEG).forEach(([id, [cat, tags]]) => Object.assign(SND[id], {cat, tags, ord:ord++, root:60}));

/* colours: each category has a hue, each sound a slight shade of it */
const hsh = s => { let h = 2166136261; for (const ch of s) { h ^= ch.charCodeAt(0); h = Math.imul(h, 16777619); } return h >>> 0; };
function tint(hex, seed) {
  const [r, g, b] = [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16) / 255);
  const mx = Math.max(r, g, b), mn = Math.min(r, g, b);
  let h = 0, s = 0, l = (mx + mn) / 2;
  if (mx != mn) { const d = mx - mn; s = l > .5 ? d / (2 - mx - mn) : d / (mx + mn); h = (mx == r ? (g - b) / d + (g < b ? 6 : 0) : mx == g ? (b - r) / d + 2 : (r - g) / d + 4) / 6; }
  const k = seed % 7 - 3;
  l = Math.max(.5, Math.min(.82, l + k * .02)); h = (h + k * .007 + 1) % 1;
  const q = l < .5 ? l * (1 + s) : l + s - l * s, p = 2 * l - q;
  const f = t => { t = (t + 1) % 1; return t < 1 / 6 ? p + (q - p) * 6 * t : t < .5 ? q : t < 2 / 3 ? p + (q - p) * (2 / 3 - t) * 6 : p; };
  return '#' + [h + 1 / 3, h, h - 1 / 3].map(t => Math.round(f(t) * 255).toString(16).padStart(2, '0')).join('');
}
const slug = s => s.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');
function add(cat, eng, name, p, desc, tags, o = {}) {
  const C = CAT[cat]; let id = slug(name), n = 2;
  while (SND[id]) id = slug(name) + '-' + n++;
  SND[id] = {name, cat, kind:o.kind || C.kind, color:tint(C.color, hsh(id)), desc:desc || '', tags:tags || '', eng, p, root:o.root ?? C.root ?? 60, def:o.def, ord:ord++};
  return id;
}

/* drum variants: the same hit made shorter, dirtier, crunchier and so on */
const VD = {Short:'but shorter', Long:'with a longer tail', Dirty:'saturated', 'Lo-Fi':'crushed and muffled', Hard:'harder, with more click', Deep:'tuned lower', Bright:'brighter and snappier', Fat:'with a fatter body', Big:'bigger and roomier', Tight:'tighter'};
const VAR = {
  kick:{S:['Short', p => ({d:p.d * .55, hold:0})], G:['Long', p => ({d:p.d * 1.7})], D:['Dirty', p => ({sat:Math.min(1, (p.sat || 0) + .45)})], L:['Lo-Fi', () => ({crush:6, vlp:2800})], H:['Hard', p => ({click:(p.click || .3) * 1.8 + .1, sat:Math.min(1, (p.sat || 0) + .25), f1:p.f1 * 1.12})], P:['Deep', p => ({f1:p.f1 * .86, f2:p.f2 * .84})]},
  snare:{S:['Short', p => ({td:(p.td ?? .11) * .7, nd:(p.nd ?? .18) * .6, nh:0})], D:['Dirty', p => ({sat:Math.min(1, (p.sat || 0) + .45)})], L:['Lo-Fi', () => ({crush:6, vlp:3800})], B:['Bright', p => ({nf:(p.nf ?? 1800) * 1.6, snap:(p.snap || 0) + .35})], F:['Fat', p => ({tl:(p.tl ?? .6) * 1.35, td:(p.td ?? .11) * 1.3, tf:(p.tf ?? 185) * .88})]},
  clap:{S:['Short', p => ({tail:(p.tail ?? .26) * .6})], D:['Dirty', p => ({sat:Math.min(1, (p.sat || 0) + .55)})], L:['Lo-Fi', () => ({crush:6, vlp:3500})], B:['Big', p => ({room:.55, rd:.7, tail:(p.tail ?? .26) * 1.3})]},
  metal:{T:['Tight', p => ({d:(p.d ?? .05) * .6, nd:p.nd && p.nd * .6})], S:['Short', p => ({d:(p.d ?? .05) * .55, nd:p.nd && p.nd * .55})], D:['Dirty', p => ({sat:Math.min(1, (p.sat || 0) + .6)})], L:['Lo-Fi', () => ({crush:5, vlp:6500})]},
  e808:{D:['Dirty', p => ({sat:Math.min(1, (p.sat || 0) + .5), vlp:p.vlp || 4000})], S:['Short', p => ({d:p.d * .45})], G:['Long', p => ({d:p.d * 1.6})]}
};
const kit = (cat, eng, noun) => (name, p, desc, tags, vars = '', o) => {
  const full = noun ? name + ' ' + noun : name;
  add(cat, eng, full, p, desc, tags, o);
  for (const k of vars) { const [adj, f] = VAR[eng][k]; add(cat, eng, adj + ' ' + full, {...p, ...f(p)}, `${full}, ${VD[adj]}`, tags, o); }
};
const one = cat => (name, eng, p, desc, tags, o) => add(cat, eng, name, p, desc, tags, o);

/* ---------------- Kicks ---------------- */
const K = kit('Kicks', 'kick', 'Kick');
K('Punchy', {f1:190, f2:52, pd:.028, d:.38, click:.45, cf:1600}, 'Tight, punchy, clean', 'house pop edm dance', 'SDH');
K('Boom', {f1:140, f2:42, pd:.055, d:.95, click:.15}, 'Round low end with a long tail', 'hip hop trap rnb', 'SD');
K('Deep House', {f1:150, f2:46, pd:.04, d:.55, click:.22, cf:1200, nl:.06, nf:6000}, 'Warm and rounded with a soft top', 'deep house garage', 'DL');
K('Techno', {f1:200, f2:48, pd:.025, d:.5, click:.5, cf:2000, sat:.55}, 'Driving and saturated', 'techno industrial warehouse', 'SG');
K('Hardstyle', {f1:330, f2:52, pd:.07, d:.48, hold:.04, click:.6, sat:1}, 'Distorted pitched punch', 'hardstyle hardcore gabber', 'S');
K('Hard', {f1:260, f2:55, pd:.04, d:.42, click:.7, sat:.8}, 'Loud and aggressive', 'hardcore hard dance', 'L');
K('Lo-Fi', {f1:150, f2:50, pd:.04, d:.35, click:.2, crush:7, vlp:2800}, 'Dusty and muffled', 'lofi chill tape', 'DS');
K('Trap', {f1:220, f2:55, pd:.028, d:.32, click:.55, cf:1800, nl:.12}, 'Short and snappy, leaves room for 808s', 'trap drill', 'DH');
K('Boom Bap', {f1:160, f2:55, pd:.05, d:.4, click:.4, ck:'noise', cf:2500, vlp:6500, sat:.2}, 'Thick, knocking, old-school', 'boom bap hip hop 90s', 'LD');
K('Sub', {f1:110, f2:40, pd:.08, d:.8, click:.05}, 'Mostly sub, felt more than heard', 'sub deep dub', 'S');
K('Click', {f1:240, f2:62, pd:.014, d:.17, click:.8, cf:3000}, 'Tiny clicky minimal kick', 'minimal microhouse', 'D');
K('Acoustic', {f1:120, f2:58, pd:.05, d:.3, click:.6, ck:'noise', cf:3500, nl:.2, nf:1500, nd:.05, vlp:5000}, 'Natural drum with a beater thud', 'rock live acoustic band', 'S');
K('Machine', {f1:180, f2:50, pd:.05, d:.6, click:.1}, 'Classic drum-machine boom', 'electro 80s drum machine', 'SDL');
K('Rumble', {f1:170, f2:45, pd:.04, d:1.1, click:.3, sat:.65, vlp:1100}, 'Long distorted rumble tail', 'techno rumble dark');
K('Afro', {f1:140, f2:60, pd:.05, d:.35, click:.35, ck:'noise', cf:1200}, 'Soft, warm and round', 'afrobeats amapiano afro house', 'D');
K('Blown', {f1:200, f2:50, pd:.05, d:.7, click:.4, sat:.95, crush:6}, 'Crunchy, blown-out distortion', 'phonk distorted', 'S');
K('Soft', {f1:120, f2:50, pd:.06, d:.4, click:0, vlp:1500}, 'Muted, gentle thump', 'ambient soft chill', 'G');
K('Bouncy', {f1:260, f2:62, pd:.06, d:.25, click:.4}, 'High-pitched and bouncy', 'jersey club baile funk');
K('Garage', {f1:150, f2:58, pd:.04, d:.26, click:.25, ck:'noise', cf:1800, vlp:4500}, 'Short, rounded 2-step kick', 'uk garage 2-step');
K('Big Room', {f1:230, f2:50, pd:.045, d:.55, click:.6, sat:.4, tail:.4}, 'Huge festival kick', 'big room edm festival', 'S');
K('Psy', {f1:300, f2:55, pd:.02, d:.22, click:.7, sat:.3}, 'Ultra tight, for rolling basslines', 'psytrance trance');
K('Dub', {f1:130, f2:48, pd:.06, d:.6, click:.08, vlp:900, tail:.3}, 'Deep, dark and rounded', 'dub dubstep reggae');

/* ---------------- 808s ---------------- */
const E8 = kit('808s', 'e808', '');
E8('Classic 808', {d:1.6, pk:2, pd:.05}, 'Smooth, long and round', 'trap hip hop', 'DS');
E8('Short 808', {d:.5, pk:2.2, pd:.04}, 'Quick and bouncy for busy lines', 'trap drill bounce');
E8('Long 808', {d:2.8, pk:1.8, pd:.06}, 'Long sustaining sub tail', 'trap rnb', 'D');
E8('Distorted 808', {d:1.6, pk:2, pd:.05, sat:.7, vlp:3200}, 'Gritty and loud, cuts through on phones', 'trap rage phonk');
E8('Punchy 808', {d:1.2, pk:3.2, pd:.03, click:.4}, 'Hard attack that hits like a kick', 'trap drill', 'D');
E8('Sub 808', {d:1.8, pk:1.15, pd:.05, vlp:320}, 'Pure sub with no attack', 'sub rnb chill');
E8('Tight 808', {d:.35, pk:2.5, pd:.03, click:.3}, 'Short hit for fast rolls', 'drill trap rolls');
E8('Drill 808', {d:1.7, pk:1.5, pd:.12, sat:.3}, 'Slow pitch drop, menacing; slide it with the Pitch lane', 'uk drill slide', 'D');
E8('Phonk 808', {d:1.2, pk:2.4, pd:.04, sat:1, crush:6}, 'Crushed and aggressive', 'phonk memphis');
E8('Warm 808', {d:1.4, pk:1.8, pd:.05, sub:.35, sat:.2, vlp:900}, 'Round with soft harmonics', 'rnb soul lofi');
E8('Growl 808', {d:1.6, pk:2, pd:.05, saw:.45, sawf:900, det:12, sat:.4}, 'Detuned growl on top of the sub', 'rage trap dark');
E8('Bouncy 808', {d:.7, pk:4, pd:.02}, 'Bouncy, pitchy attack', 'jersey bounce trap');
E8('Muted 808', {d:.9, pk:1.5, pd:.04, vlp:220}, 'Deep and dark, no top end', 'dark lofi');
E8('Fuzz 808', {d:2, pk:2, pd:.05, sat:.95, vlp:5500}, 'Fuzzy, wide-open distortion', 'rage hyperpop distorted');
E8('Boom 808', {d:2.2, pk:2.4, pd:.06, click:.15}, 'Big booming hit with a long tail', 'trap boom');
E8('Trap 808', {d:1.8, pk:2.2, pd:.045, sat:.35}, 'Modern trap staple with a little grit', 'trap', 'S');
E8('Knock 808', {d:1, pk:3, pd:.035, click:.6, ck:'noise', sat:.5}, 'Knocking attack and grit', 'detroit trap knock');
E8('Smooth 808', {d:2, pk:1.4, pd:.08, sat:.1}, 'Soft attack, long sustain', 'rnb smooth');
E8('Triangle 808', {wav:'triangle', d:1.4, pk:1.6, pd:.03}, 'Brighter triangle-wave 808 that shows up on small speakers', 'clean phone speakers');

/* ---------------- Snares ---------------- */
const SN = kit('Snares', 'snare', 'Snare');
SN('Tight', {tf:220, td:.07, nd:.1, nf:2500, snap:.4}, 'Short and crisp', 'pop house', 'DL');
SN('Fat', {tf:170, td:.16, tl:.9, nd:.25, nf:1200, sat:.3}, 'Thick body, big crack', 'hip hop rock', 'SD');
SN('Trap', {tf:200, td:.09, nd:.16, nf:2200, snap:.5, nl:.8}, 'Bright and snappy', 'trap drill', 'DS');
SN('Lo-Fi', {tf:180, td:.12, nd:.18, nf:1500, crush:6, vlp:4000}, 'Dusty and soft', 'lofi chill', 'D');
SN('Boom Bap', {tf:190, td:.14, nd:.22, nf:1300, nt:'bandpass', nq:.6, sat:.35, vlp:7000}, 'Crunchy knocking backbeat', 'boom bap hip hop 90s', 'S');
SN('Rock', {tf:200, t2:1.6, td:.16, nd:.3, nf:2000, rl:.3, rf:4500, rd:.25}, 'Acoustic, rattly and open', 'rock live acoustic band', 'S');
SN('Machine', {tf:240, tw:'sine', td:.08, nd:.12, nf:3500, snap:.3}, 'Clean drum-machine snap', 'electro 80s drum machine', 'DL');
SN('Noise', {tl:.1, nd:.22, nf:2800, nl:1}, 'All noise, sharp hiss', 'electro edm', 'S');
SN('Brush', {tl:.15, nd:.35, nf:4000, na:.015}, 'Soft brushed swish', 'jazz lofi soft');
SN('Clap', {tf:200, td:.1, nd:.18, cl:3}, 'Snare and clap stacked together', 'trap pop layered');
SN('Garage', {tf:250, td:.06, nd:.12, nf:3000, snap:.5, nt:'bandpass', nq:1.2}, 'Clipped 2-step snare', 'uk garage 2-step');
SN('Dembow', {tf:210, td:.1, nd:.15, nf:1800, sat:.2}, 'Punchy reggaeton snare', 'reggaeton dembow latin');
SN('Break', {tf:180, td:.13, nd:.25, nf:1600, sat:.5, vlp:6000, snap:.2}, 'Crunchy break-style snare', 'breakbeat jungle dnb', 'S');
SN('Piccolo', {tf:330, td:.1, nd:.14, nf:3000}, 'High, tight crack', 'funk pop', 'D');
SN('Deep', {tf:140, td:.2, nd:.3, nf:900}, 'Low, dark and roomy', 'dark halftime', 'S');
SN('Snap', {tf:280, td:.04, nd:.07, nf:4000, snap:.8}, 'Tiny, ultra-short snap', 'minimal trap');
SN('Gated', {tf:190, td:.12, nd:.08, nh:.16, nf:1700}, 'Big gated 80s snare', '80s synthwave pop');
SN('Dubstep', {tf:200, td:.18, tl:.9, nd:.3, nf:2500, sat:.6, snap:.4}, 'Huge distorted halftime crack', 'dubstep halftime riddim');
SN('Jungle', {tf:230, td:.09, nd:.14, nf:2600, sat:.3, crush:7}, 'Bright chopped break snare', 'jungle dnb');
SN('Rim', {tf:420, td:.05, t2:2.3, nd:.08, nf:3500, nl:.4}, 'Snare and rim in one', 'reggae dancehall');

/* ---------------- Claps ---------------- */
const CL = kit('Claps', 'clap', 'Clap');
CL('Tight', {tail:.15, sp:.009, bf:1400}, 'Short and dry', 'pop house', 'D');
CL('Big', {n:4, sp:.013, tail:.42, room:.5, rd:.6}, 'Wide and roomy', 'pop edm', 'L');
CL('Trap', {sp:.008, tail:.22, bf:1600, q:1.1, hp:800}, 'Bright layered trap clap', 'trap drill', 'SD');
CL('House', {sp:.012, tail:.3, bf:1200, room:.25}, 'Classic house clap', 'house disco', 'S');
CL('Lo-Fi', {crush:6, vlp:3500, tail:.25}, 'Dusty clap', 'lofi chill');
CL('Dirty', {sat:.7}, 'Crunchy distorted clap', 'phonk techno');
CL('Snap', {n:2, sp:.006, tail:.1, bf:2200}, 'Snappy, almost a finger snap', 'pop trap');
CL('Machine', {n:4, sp:.01, tail:.3, bf:950, q:2}, 'Drum-machine classic', 'electro 80s', 'L');
CL('Crowd', {n:6, sp:.007, jit:.006, tail:.35, room:.4}, 'Many hands clapping together', 'gospel live pop');
CL('Reverb', {room:.9, rd:1.2, tail:.3}, 'Drenched in room', 'ambient pop');
CL('Soft', {bf:800, q:.9, tail:.2, vlp:3000}, 'Mellow and muted', 'lofi rnb');
CL('Thin', {bf:2500, hp:1500, tail:.18}, 'Light and airy', 'pop house');

/* ---------------- Rims & Snaps ---------------- */
const RS = one('Rims & Snaps');
RS('Finger Snap', 'noisy', {ft:'bandpass', f:2800, q:2.5, a:.001, d:.06, tail:.15, td:.12}, 'Crisp finger snap', 'pop trap rnb');
RS('Roomy Snap', 'noisy', {ft:'bandpass', f:2500, q:2, a:.001, d:.08, tail:.5, td:.45}, 'Finger snap in a big room', 'pop ambient');
RS('Dry Snap', 'noisy', {ft:'bandpass', f:3200, q:3, a:.001, d:.04}, 'Short dry snap', 'minimal pop');
RS('Side Stick', 'membrane', {f1:600, f2:500, pd:.02, d:.05, nl:.6, nf:3500, nd:.02}, 'Woody side-stick click', 'rock jazz ballad');
RS('Rimshot', 'membrane', {f1:420, f2:380, pd:.02, d:.08, p2:2.1, l2:.5, nl:.5, nf:2500}, 'Ringing rimshot', 'reggae funk');
RS('Tick Rim', 'membrane', {f1:1700, f2:1600, pd:.01, d:.03, nl:.3, nf:5000}, 'Tiny high tick', 'minimal techno');
RS('Woody Rim', 'membrane', {f1:800, f2:760, pd:.01, d:.06, wav:'triangle', nl:.2}, 'Woody tock', 'afro latin');
RS('Square Rim', 'membrane', {f1:1200, f2:1150, pd:.01, d:.05, wav:'square', vlp:4000}, 'Square-wave drum-machine rim', 'trap electro');
RS('Lo-Fi Rim', 'membrane', {f1:500, f2:470, pd:.01, d:.06, p2:2.3, l2:.4, nl:.4, nf:2400, crush:5}, 'Crunchy rim', 'lofi');
RS('Knock', 'membrane', {f1:300, f2:220, pd:.02, d:.07, nl:.4, nf:1500}, 'Knuckle-on-wood knock', 'lofi foley');
RS('Machine Rim', 'membrane', {f1:1000, f2:800, pd:.01, d:.04, wav:'triangle', p2:1.6, l2:.6}, 'Drum-machine rim', 'electro house techno');
RS('Click', 'noisy', {ft:'highpass', f:6000, q:.7, a:.0005, d:.012}, 'Tiny click for ghost notes', 'minimal glitch');
RS('Trap Rim', 'membrane', {f1:1500, f2:1450, pd:.01, d:.035, wav:'square', nl:.2, nf:6000, vlp:6000}, 'Short bright rim for trap', 'trap drill');

/* ---------------- Hats ---------------- */
const HH = kit('Hats', 'metal', 'Hat');
HH('Crisp', {d:.045, hp:8000}, 'Classic metallic tick', 'house trap pop closed', 'TDL');
HH('Trap', {d:.035, hp:9000, bp:11000, nl:.3}, 'Tight hat for rolls', 'trap drill rolls closed', 'D');
HH('Soft', {d:.06, hp:6000, bp:8000, ml:.6, nl:.4, a:.004, vlp:9000}, 'Gentle and airy', 'lofi rnb chill closed');
HH('Noise', {ml:0, nl:1, nhp:7500, d:.05}, 'Pure noise hi-hat', 'electro techno closed', 'TL');
HH('House', {set:'b', d:.07, hp:7500}, 'Shuffly house hat', 'house garage closed', 'D');
HH('Lo-Fi', {d:.05, crush:5, vlp:7000}, 'Dusty and crunchy', 'lofi boom bap closed');
HH('Analog', {fs:.9, d:.055, bp:9000, nl:.15}, 'Warm drum-machine hat', 'electro 80s closed', 'T');
HH('Tick', {d:.02, hp:10000}, 'Super-short tick', 'minimal trap closed');
HH('Dark', {hp:4500, bp:6000, d:.06, nl:.2}, 'Low and dark', 'dark techno closed');
HH('Pedal', {d:.04, hp:5500, bp:7000, nl:.5, a:.003}, 'Foot-pedal chick', 'rock jazz live closed');
HH('Bright', {hp:10000, bp:12500, d:.05}, 'Shimmering sharp top', 'edm pop closed');
HH('Ringy', {set:'cym', d:.09, bq:3, hp:6500}, 'Ringing metallic hat', 'techno industrial closed');
HH('Dirty', {d:.05, sat:.7}, 'Saturated hat', 'phonk techno closed');
HH('Acoustic', {set:'cym', fs:1.2, d:.06, nl:.6, nhp:7000, a:.002}, 'Natural stick on a hi-hat', 'rock live band closed');
HH('Shuffle', {d:.075, hp:7000, nl:.25, a:.006}, 'Loose shuffling hat', 'garage swing closed');

/* ---------------- Open Hats ---------------- */
const OH = kit('Open Hats', 'metal', 'Open Hat');
OH('Classic', {d:.35}, 'Drum-machine open hat', 'house disco electro', 'SD');
OH('Long', {d:.7}, 'Long and sizzling', 'house trance');
OH('House', {set:'b', d:.3, hp:7500}, 'Offbeat house staple', 'house deep house', 'DL');
OH('Trap', {d:.28, hp:9000}, 'Bright and short', 'trap drill');
OH('Noise', {ml:0, nl:1, d:.35}, 'Hissy open hat', 'electro techno');
OH('Lo-Fi', {d:.35, crush:5, vlp:6000}, 'Dusty open hat', 'lofi boom bap');
OH('Dark', {hp:4500, bp:6500, d:.45}, 'Low, dark open hat', 'dark techno');
OH('Acoustic', {set:'cym', nl:.5, d:.55, a:.003}, 'Natural open hi-hat', 'rock live');
OH('Sizzle', {set:'cym', d:.8, bq:2, nl:.3}, 'Sizzling wash', 'trance edm');
OH('Swell', {d:.4, a:.12}, 'Swelling, reversed feel', 'garage future');
OH('Disco', {d:.25, hp:8000, bp:10000, a:.002, nl:.3}, 'Disco offbeat sizzle', 'disco nu-disco funk');

/* ---------------- Cymbals ---------------- */
const CY = one('Cymbals');
CY('Crash', 'metal', {set:'cym', bp:7000, bq:.7, hp:4500, d:2.2, nl:.5, nhp:5000, a:.002}, 'Bright crash', 'rock pop edm');
CY('Dark Crash', 'metal', {set:'cym', fs:.85, bp:4500, bq:.7, hp:2500, d:2.6, nl:.5, nhp:3000, a:.002}, 'Dark, washy crash', 'rock cinematic');
CY('Short Crash', 'metal', {set:'cym', bp:7000, bq:.7, hp:4500, d:1, nl:.5, nhp:5000, a:.002}, 'Quick crash for fills', 'pop rock');
CY('Big Crash', 'metal', {set:'cym', bp:6500, bq:.6, hp:3800, d:3.5, nl:.6, nhp:4000, a:.003}, 'Huge crash with a long tail', 'edm festival cinematic');
CY('Ride', 'metal', {set:'cym', fs:1.4, bp:8000, bq:2, hp:5000, d:1.2, nl:.15, bell:[3150, .3, .9]}, 'Ride cymbal ping', 'jazz rock house');
CY('Ride Bell', 'metal', {set:'cym', fs:1.6, bp:5500, bq:3, hp:3000, d:1.4, nl:.05, bell:[2650, .9, 1.5]}, 'Bell of the ride', 'latin jazz house');
CY('China', 'metal', {set:'cym', fs:.8, bq:1.2, hp:2500, bp:5000, d:1.6, nl:.4, sat:.5}, 'Trashy china', 'rock metal');
CY('Splash', 'metal', {set:'cym', fs:1.2, bp:8500, hp:6000, d:.6, nl:.5, nhp:6500}, 'Quick splash', 'pop funk');
CY('Lo-Fi Crash', 'metal', {set:'cym', bp:6000, hp:4000, d:2, nl:.5, crush:5, vlp:6000}, 'Crunchy, dusty crash', 'lofi boom bap');
CY('Noise Crash', 'metal', {ml:0, nl:1, nhp:4000, d:1.8}, 'Drum-machine noise crash', 'electro 80s');
CY('Machine Ride', 'metal', {set:'808', fs:1.8, bp:9000, hp:6000, d:.9}, 'Drum-machine ride', 'techno house');
CY('Sizzle Ride', 'metal', {set:'cym', fs:1.3, bp:9000, bq:1.5, hp:5500, d:2, nl:.4, bell:[3300, .2, 1]}, 'Sizzling ride wash', 'jazz trance');
CY('Gong', 'modal', {m:[[1, 1, 6], [1.52, .6, 4], [2.03, .5, 3.5], [2.74, .4, 2.5], [3.38, .3, 2]], st:.4, sf:300, sd:.08, det:3}, 'Deep shimmering gong', 'cinematic ambient asian', {root:43});
CY('Finger Cymbal', 'modal', {m:[[1, 1, 1.8], [2.4, .6, 1.2], [4.1, .3, .6]], st:.1, sf:6000}, 'Tiny bright finger cymbal', 'world belly dance', {root:93});

/* ---------------- Toms ---------------- */
const TM = (name, p, desc, tags, o) => add('Toms', 'membrane', name, p, desc, tags, o);
TM('Floor Tom', {f1:115, f2:78, pd:.1, d:.6, nl:.3, nf:1500}, 'Deep floor tom', 'rock live fill');
TM('Mid Tom', {f1:170, f2:120, pd:.09, d:.45, nl:.3, nf:1800}, 'Rack tom for fills', 'rock pop fill');
TM('High Tom', {f1:250, f2:180, pd:.08, d:.35, nl:.3, nf:2200}, 'High rack tom', 'rock pop fill');
TM('Machine Tom Low', {f1:150, f2:100, pd:.1, d:.4}, 'Low drum-machine tom', 'electro 80s house');
TM('Machine Tom High', {f1:260, f2:190, pd:.08, d:.3}, 'High drum-machine tom', 'electro 80s house');
TM('Synth Tom', {f1:400, f2:90, pd:.15, d:.5, wav:'triangle'}, 'Laser-like pitch sweep', 'disco electro');
TM('Disco Tom', {f1:650, f2:150, pd:.3, d:.6, wav:'triangle', vlp:3000}, 'Long pew-pew disco tom', 'disco 70s');
TM('Rock Tom', {f1:140, f2:95, pd:.12, d:.55, p2:1.5, l2:.3, nl:.4, nf:1600, sat:.2}, 'Big acoustic tom', 'rock live');
TM('Lo-Fi Tom', {f1:160, f2:110, pd:.08, d:.35, nl:.2, crush:6, vlp:3000}, 'Dusty tom', 'lofi boom bap');
TM('Timpani', {f1:86, f2:82.41, pd:.05, d:1.6, p2:1.5, l2:.4, d2:1, nl:.2, nf:400}, 'Orchestral kettle drum, plays in tune', 'cinematic orchestral', {root:40});
TM('Taiko', {f1:90, f2:60, pd:.08, d:.9, nl:.5, nf:600, sat:.3}, 'Huge ceremonial drum hit', 'cinematic epic asian');
TM('Roto Tom', {f1:320, f2:260, pd:.05, d:.25, p2:2.2, l2:.3, nl:.2}, 'Bright tunable roto tom', 'funk latin');

/* ---------------- Percussion ---------------- */
const PC = one('Percussion'), DK = {kind:'drum'};
PC('Conga High', 'membrane', {f1:380, f2:345, pd:.02, d:.3, p2:1.48, l2:.25, d2:.15, nl:.25, nf:2500, nd:.015}, 'Open high conga', 'latin afro house');
PC('Conga Low', 'membrane', {f1:260, f2:232, pd:.02, d:.4, p2:1.48, l2:.25, d2:.2, nl:.2, nf:2000, nd:.015}, 'Deep open conga', 'latin afro house');
PC('Conga Slap', 'membrane', {f1:400, f2:360, pd:.015, d:.12, nl:.8, nf:3000, nd:.03}, 'Sharp conga slap', 'latin afro');
PC('Conga Mute', 'membrane', {f1:340, f2:320, pd:.01, d:.06, nl:.5, nf:2200, nd:.02}, 'Muted conga tap', 'latin afro');
PC('Bongo High', 'membrane', {f1:540, f2:500, pd:.015, d:.14, p2:1.6, l2:.3, d2:.08, nl:.3, nf:3500, nd:.012}, 'Bright high bongo', 'latin salsa');
PC('Bongo Low', 'membrane', {f1:400, f2:370, pd:.015, d:.18, p2:1.6, l2:.3, d2:.1, nl:.3, nf:3000, nd:.012}, 'Low bongo', 'latin salsa');
PC('Timbale', 'membrane', {f1:620, f2:570, pd:.02, d:.35, p2:1.55, l2:.5, d2:.25, nl:.4, nf:4000, nd:.02}, 'Bright ringing shell', 'latin salsa');
PC('Djembe Bass', 'membrane', {f1:120, f2:80, pd:.04, d:.3, nl:.2, nf:800}, 'Deep hand-drum bass', 'afro world');
PC('Djembe Tone', 'membrane', {f1:300, f2:280, pd:.02, d:.2, nl:.3, nf:2000}, 'Open hand-drum tone', 'afro world');
PC('Djembe Slap', 'membrane', {f1:420, f2:400, pd:.01, d:.08, nl:.9, nf:3500, nd:.03}, 'Sharp hand-drum slap', 'afro world');
PC('Tabla Bend', 'membrane', {f1:85, f2:140, pd:.12, d:.6, nl:.1, nf:600}, 'Bending bass hand drum', 'indian world');
PC('Tabla Ring', 'membrane', {f1:520, f2:520, pd:.01, d:.5, p2:2, l2:.5, d2:.35, nl:.25, nf:3000}, 'Ringing tabla tone', 'indian world');
PC('Log Drum', 'membrane', {f1:235, f2:130.81, pd:.012, d:.55, sat:.35}, 'Amapiano log drum; play melodies with it', 'amapiano log drum afro house', {root:48});
PC('Deep Log Drum', 'membrane', {f1:118, f2:65.41, pd:.012, d:.8, sat:.45}, 'Sub-heavy log drum', 'amapiano log drum', {root:36});
PC('Woody Log Drum', 'membrane', {f1:260, f2:130.81, pd:.01, d:.35, nl:.3, nf:1200, sat:.2}, 'Knocky, woody log drum', 'amapiano afro house', {root:48});
PC('Cowbell', 'metal', {set:'cow', bp:2600, bq:2.5, hp:500, d:.3, d1:.04, l2:.35}, 'Classic drum-machine cowbell', 'electro house 80s');
PC('Phonk Cowbell', 'metal', {set:'cow', bp:2400, bq:2, hp:400, d:.45, d1:.05, l2:.45, sat:.6}, 'Gritty cowbell for melodies', 'phonk memphis drift');
PC('Agogo High', 'modal', {m:[[1, 1, .35], [2.3, .4, .15], [4.1, .15, .08]], st:.15, sf:4000}, 'Bright agogo bell', 'latin samba afro', {...DK, root:81});
PC('Agogo Low', 'modal', {m:[[1, 1, .4], [2.3, .4, .18], [4.1, .15, .08]], st:.15, sf:3500}, 'Low agogo bell', 'latin samba afro', {...DK, root:76});
PC('Clave', 'modal', {m:[[1, 1, .06], [2.9, .15, .02]], st:.2, sf:5000}, 'Hard wooden clave', 'latin salsa reggaeton', {...DK, root:99});
PC('Woodblock', 'modal', {m:[[1, 1, .07], [2.7, .3, .03]], st:.3, sf:3000}, 'Hollow woodblock', 'latin percussion', {...DK, root:84});
PC('Low Woodblock', 'modal', {m:[[1, 1, .08], [2.7, .3, .03]], st:.3, sf:2500}, 'Lower woodblock', 'latin percussion', {...DK, root:77});
PC('Soft Shaker', 'noisy', {ft:'bandpass', f:5500, q:.9, a:.02, d:.09}, 'Gentle shaker', 'pop lofi afro');
PC('Fast Shaker', 'noisy', {ft:'bandpass', f:7000, q:1, a:.005, d:.05}, 'Tight shaker for 16ths', 'afro house reggaeton');
PC('Egg Shaker', 'noisy', {ft:'bandpass', f:6500, q:1.2, a:.01, d:.05, n:2, sp:.035}, 'Back-and-forth egg shaker', 'pop acoustic');
PC('Tambourine', 'noisy', {ft:'highpass', f:7000, q:.7, a:.002, d:.12, jl:.8, jd:.18}, 'Jingly tambourine', 'pop gospel motown');
PC('Tambourine Shake', 'noisy', {ft:'highpass', f:6500, q:.7, a:.01, d:.06, n:3, sp:.03, jl:.6, jd:.25}, 'Shaken tambourine', 'pop gospel');
PC('Cabasa', 'noisy', {ft:'highpass', f:5000, q:.7, a:.008, d:.06}, 'Scratchy cabasa', 'latin bossa');
PC('Guiro', 'noisy', {ft:'bandpass', f:3500, q:2, a:.002, d:.012, n:9, sp:.014, ramp:1}, 'Scraped guiro', 'latin cumbia');
PC('Castanets', 'noisy', {ft:'bandpass', f:3800, q:3, a:.0005, d:.025, n:2, sp:.016}, 'Clicky castanets', 'flamenco latin');
PC('Shekere', 'noisy', {ft:'bandpass', f:4000, q:.8, a:.015, d:.1, n:2, sp:.02}, 'Beaded gourd shake', 'afro world');
PC('Rain Stick', 'noisy', {ft:'bandpass', f:5000, q:1, a:.002, d:.02, n:40, sp:.04, jit:.03}, 'Trickling rain stick', 'ambient world');
PC('Triangle', 'modal', {m:[[1, 1, 2], [2.76, .5, 1.3], [5.4, .35, .9], [8.9, .2, .6]], st:.1, sf:8000}, 'Ringing triangle', 'latin pop', {...DK, root:93});
PC('Muted Triangle', 'modal', {m:[[1, 1, .12], [2.76, .5, .08], [5.4, .35, .05]], st:.1, sf:8000}, 'Short muted triangle', 'latin pop', {...DK, root:93});
PC('Metal Hit', 'modal', {m:[[1, 1, .6], [2.4, .7, .4], [3.9, .5, .3], [5.7, .3, .2]], st:.3, sf:5000}, 'Anvil-like metal strike', 'industrial trap cinematic', {...DK, root:76});
PC('Pipe Hit', 'modal', {m:[[1, 1, .5], [2.76, .6, .3], [5.4, .3, .2]], st:.2, sf:3000}, 'Struck metal pipe', 'industrial', {...DK, root:72});
PC('Glass Tink', 'modal', {m:[[1, 1, .25], [2.32, .5, .2], [4.25, .3, .15]], st:.1, sf:7000}, 'Glassy tink', 'pop ambient', {...DK, root:91});
PC('Bottle', 'modal', {m:[[1, 1, .18], [2, .2, .1]], st:.25, sf:2000}, 'Tapped glass bottle', 'lofi foley', {...DK, root:84});
PC('Hand Drum', 'membrane', {f1:200, f2:170, pd:.03, d:.25, nl:.4, nf:1800}, 'Soft hand drum', 'world acoustic');
PC('Udu', 'membrane', {f1:120, f2:170, pd:.06, d:.4, vlp:700}, 'Watery clay-pot boop', 'world ambient');
PC('Bucket', 'membrane', {f1:350, f2:300, pd:.02, d:.12, nl:.7, nf:1500, sat:.5}, 'Trashy bucket hit', 'street foley');
PC('Blip Perc', 'membrane', {f1:1200, f2:300, pd:.015, d:.07, wav:'triangle'}, 'Zappy drum-machine blip', 'electro glitch');
PC('Pop Perc', 'membrane', {f1:900, f2:600, pd:.01, d:.05}, 'Bubbly pop', 'hyperpop glitch');
PC('Whistle', 'va', {o:[['sine', 0, 0, 1]], vib:[11, 70, 0], nz:.04, a:.01, d:.1, s:.9, r:.05, cut:9000}, 'Samba whistle', 'samba carnival latin', {...DK, root:91});

/* ---------------- Bass ---------------- */
const BS = one('Bass');
BS('Reese Bass', 'va', {o:[['sawtooth', 0, -14, 1], ['sawtooth', 0, 14, 1]], sub:.5, cut:700, kt:.3, q:1.2, a:.01, d:.3, s:1, r:.15, sat:.3}, 'Wide, detuned growl', 'dnb jungle neuro');
BS('Acid Bass', 'va', {o:[['sawtooth', 0, 0, 1]], cut:280, kt:.4, q:14, fe:3.5, fd:.18, a:.003, d:.2, s:.7, r:.05, sat:.3}, 'Squelchy resonant acid line', 'acid house techno');
BS('Acid Square', 'va', {o:[['square', 0, 0, 1]], cut:300, kt:.4, q:13, fe:3.2, fd:.16, a:.003, d:.2, s:.6, r:.05, sat:.35}, 'Hollow squelchy acid', 'acid techno');
BS('Pluck Bass', 'va', {o:[['sawtooth', 0, 0, 1], ['square', -12, 0, .5]], cut:250, q:3, fe:3, fd:.12, a:.003, d:.25, s:0, r:.1}, 'Short plucky bass', 'house pop edm');
BS('FM Bass', 'fm', {mr:1, i0:4, i1:.8, id:.12, a:.003, d:.4, s:.6, r:.1}, 'Punchy, with a metallic edge', 'electro funk');
BS('Wobble Bass', 'va', {o:[['sawtooth', 0, -6, 1], ['square', 0, 6, .8]], sub:.6, cut:350, q:6, wob:[1, 3], s:1, r:.1, sat:.4}, 'Tempo-synced wobble', 'dubstep brostep');
BS('Slow Wobble Bass', 'va', {o:[['sawtooth', 0, -6, 1], ['square', 0, 6, .8]], sub:.6, cut:350, q:6, wob:[2, 3], s:1, r:.1, sat:.4}, 'Half-speed wobble', 'dubstep halftime');
BS('Square Bass', 'va', {o:[['square', 0, 0, 1]], sub:.4, cut:900, q:1, fe:1, fd:.2, s:.8}, 'Hollow retro square', 'synthwave electro');
BS('Fat Mono Bass', 'va', {o:[['sawtooth', 0, 0, 1], ['sawtooth', -12, 6, .8]], cut:500, q:4, fe:2, fd:.25, s:.9, sat:.2}, 'Thick analog mono bass', 'funk disco synthwave');
BS('Organ Bass', 'organ', {db:[8, 0, 8, 4, 0, 0, 0, 0, 0], click:.2, r:.05}, 'Rounded house organ bass', 'deep house garage 90s');
BS('80s Bass', 'va', {o:[['sawtooth', 0, 0, 1], ['pulse25', 0, 7, .7]], cut:600, q:3, fe:2.5, fd:.3, s:.5}, 'Bright 80s synth bass', 'synthwave 80s pop');
BS('Pure Sub', 'va', {o:[['sine', 0, 0, 1]], cut:2000, a:.01, s:1, r:.08}, 'Clean sine sub', 'sub deep dub');
BS('Growl Bass', 'va', {o:[['sawtooth', 0, -8, 1], ['sawtooth', 0, 8, 1], ['square', -12, 0, .6]], cut:600, q:8, wob:[.5, 2], s:1, sat:.8, vlp:3500}, 'Aggressive growl', 'dubstep riddim');
BS('Rubber Bass', 'va', {o:[['triangle', 0, 0, 1]], sub:.5, cut:1200, fe:2, fd:.08, s:.6}, 'Bouncy and rubbery', 'funk pop');
BS('Slap Bass', 'fm', {mr:3, i0:6, i1:.4, id:.05, a:.002, d:.5, s:.3, r:.1}, 'Funky slap-style pop', 'funk disco');
BS('Finger Bass', 'ks', {dec:1.6, br:.35, damp:.55, pk:.2, lvl:.6, gate:1, r:.08}, 'Plucked electric bass', 'funk rock pop soul guitar');
BS('Upright Bass', 'ks', {dec:1.2, br:.2, damp:.6, pk:.15, lvl:.6, gate:1, r:.1, bod:900}, 'Warm upright-style bass', 'jazz lofi');
BS('Donk Bass', 'fm', {mr:1.5, i0:8, i1:0, id:.03, a:.002, d:.15, s:0, r:.05}, 'Bouncy donk', 'hard house bounce');
BS('Funk Bass', 'va', {o:[['square', 0, 0, 1]], cut:400, q:6, fe:2.5, fd:.1, s:.4}, 'Funky synth bass', 'funk g-funk');
BS('Garage Bass', 'va', {o:[['sine', 0, 0, 1], ['sawtooth', 0, 0, .3]], cut:800, fe:1.5, fd:.15, s:.8}, 'UK garage bounce', 'uk garage 2-step');
BS('Dub Bass', 'va', {o:[['sine', 0, 0, 1], ['triangle', 0, 0, .5]], cut:400, a:.01, s:1, r:.2, vlp:600}, 'Deep, round dub bass', 'dub reggae');
BS('Distorted Bass', 'va', {o:[['sawtooth', 0, 0, 1]], sub:.5, cut:1500, s:.9, sat:.9}, 'Overdriven and fuzzy', 'rock rage industrial');
BS('Techno Bass', 'va', {o:[['sawtooth', 0, 0, 1]], cut:200, q:5, fe:3, fd:.07, s:.1, sat:.3}, 'Short, rumbly techno bass', 'techno');
BS('Rolling Bass', 'va', {o:[['sawtooth', 0, -5, 1], ['sawtooth', 0, 5, 1]], cut:350, q:2, fe:2.5, fd:.09, s:.2}, 'Rolling offbeat bass', 'trance psytrance');
BS('Neuro Bass', 'va', {o:[['sawtooth', 0, -10, 1], ['pulse12', 0, 10, 1]], cut:1000, q:10, wob:[.25, 2], s:1, sat:.7}, 'Twisting neuro bass', 'neurofunk dnb');
BS('Mellow Bass', 'va', {o:[['triangle', 0, 0, 1]], sub:.3, cut:700, a:.01, d:.5, s:.6, vlp:1200}, 'Soft, round lo-fi bass', 'lofi chill rnb');
BS('Chip Bass', 'va', {o:[['pulse25', 0, 0, 1]], cut:6000, s:1, r:.03}, 'Video-game bass', 'chiptune 8-bit game');
BS('Saw Bass', 'va', {o:[['sawtooth', 0, 0, 1]], sub:.3, cut:1500, s:.9}, 'Bright saw bass', 'electro house');
BS('Phat Bass', 'va', {o:[['sawtooth', 0, -20, 1], ['sawtooth', 0, 20, 1], ['sawtooth', -12, 0, .7]], cut:900, s:1}, 'Huge detuned stack', 'edm big room');
BS('Sub Pluck', 'va', {o:[['sine', 0, 0, 1]], cut:3000, a:.002, d:.3, s:0, r:.1}, 'Short sine pluck', 'house garage');
BS('Hoover Bass', 'va', {o:[['sawtooth', 0, -30, 1], ['sawtooth', 0, 30, 1], ['sawtooth', -12, 0, 1]], cut:1500, q:1, pdip:[-5, .12], s:1, sat:.3}, 'Rave hoover with a pitch scoop', 'rave hardcore jungle 90s');
BS('Muted Pick Bass', 'ks', {dec:.4, br:.3, damp:.6, lvl:.6, gate:1, r:.05}, 'Muted, picked bass', 'rock indie guitar');
BS('Electro Bass', 'va', {o:[['sawtooth', 0, 0, 1], ['square', 0, 12, .3]], cut:500, q:4, fe:3, fd:.06, s:.5}, 'Snappy electro bass', 'electro house');
BS('Sine Bass', 'va', {o:[['sine', 0, 0, 1], ['sine', 12, 0, .15]], cut:3000, a:.005, d:.5, s:.8, r:.1}, 'Round sine with a hint of octave', 'rnb pop');

/* ---------------- Leads ---------------- */
const LD = one('Leads');
LD('Supersaw Lead', 'va', {o:[['sawtooth', 0, 0, 1]], uni:7, us:32, cut:4000, kt:.3, q:1, fe:.5, fd:.3, a:.005, d:.3, s:.8, r:.2}, 'Huge detuned EDM saw', 'edm trance future bass', {def:{rev:.25, dly:.15}});
LD('Square Lead', 'va', {o:[['square', 0, 0, 1]], cut:2500, vib:[5.5, 12, .25], s:.85, r:.12}, 'Hollow retro square', 'synthwave 80s chiptune');
LD('Chip Lead', 'va', {o:[['pulse25', 0, 0, 1]], cut:9000, vib:[6, 15, .2], a:.002, s:.9, r:.05}, '8-bit game melody', 'chiptune 8-bit game');
LD('Soft Sine Lead', 'va', {o:[['sine', 0, 0, 1], ['sine', 12, 0, .15]], vib:[5, 10, .2], a:.02, s:.9, r:.15, cut:8000}, 'Pure, soft tone', 'rnb lofi ambient');
LD('Saw Lead', 'va', {o:[['sawtooth', 0, -5, 1], ['sawtooth', 0, 5, 1]], cut:3500, q:2, vib:[5.5, 8, .3], s:.8}, 'Classic analog saw', 'synthwave edm');
LD('Screamer Lead', 'va', {o:[['sawtooth', 0, -8, 1], ['square', 12, 8, .5]], cut:2000, q:9, fe:2, fd:.4, fs:.3, sat:.6}, 'Screaming resonant lead', 'rave hardstyle');
LD('FM Lead', 'fm', {mr:2, i0:3, i1:1.5, id:.4, a:.01, d:.5, s:.8, r:.15, vib:[5.5, 10, .2]}, 'Bright digital lead', '80s pop');
LD('Whistle Lead', 'va', {o:[['sine', 0, 0, 1]], nz:.08, nzf:3000, vib:[5.8, 25, .1], a:.04, s:.9, r:.15, cut:9000}, 'Airy whistle', 'pop g-funk west coast');
LD('Trance Lead', 'va', {o:[['sawtooth', 0, 0, 1]], uni:5, us:20, cut:2500, fe:1.5, fd:.2, s:.6, sat:.2}, 'Bright trance lead', 'trance edm', {def:{dly:.25, rev:.25}});
LD('Acid Lead', 'va', {o:[['sawtooth', 0, 0, 1]], cut:600, q:12, fe:3, fd:.25, s:.3, sat:.4}, 'Squelchy acid lead', 'acid techno');
LD('Brass Lead', 'va', {o:[['sawtooth', 0, -4, 1], ['sawtooth', 0, 4, 1]], cut:900, q:1, fe:2, fa:.06, fd:.3, fs:.3, a:.02, s:.9}, 'Brassy synth lead', 'funk 80s');
LD('Warble Lead', 'va', {o:[['triangle', 0, -10, 1], ['sawtooth', 0, 10, .4]], vib:[4, 20, 0], vlp:2500, s:.85}, 'Warbly lo-fi lead', 'lofi chill vaporwave');
LD('Theremin', 'va', {o:[['sine', 0, 0, 1]], vib:[6.2, 35, .05], a:.15, s:1, r:.3, cut:6000}, 'Spooky wavering tone', 'horror sci-fi');
LD('Organ Lead', 'organ', {db:[0, 0, 8, 8, 8, 0, 0, 0, 8], perc:[3, .6, .2], vib:[6.5, 12]}, 'Percussive organ lead', 'funk rock jazz');
LD('Hard Lead', 'va', {o:[['sawtooth', 0, -12, 1], ['sawtooth', 0, 12, 1]], cut:5000, s:.9, sat:.9}, 'Distorted hardstyle lead', 'hardstyle rawstyle');
LD('Pulse Lead', 'va', {o:[['pulse12', 0, 0, 1], ['pulse25', 0, 7, .6]], cut:3000, vib:[5, 10, .3], s:.8}, 'Nasal, thin pulse', 'synthwave chiptune');
LD('Talk Lead', 'vox', {v:'o', vib:[5.5, 12, .15], a:.01, s:.9, r:.1}, 'Talky formant lead', 'funk talkbox g-funk');
LD('Bell Lead', 'fm', {mr:3.5, i0:3, i1:.3, id:.25, d:1.2, s:.2, r:.3}, 'Bell-like lead', 'pop trap');
LD('Fat Lead', 'va', {o:[['sawtooth', 0, -7, 1], ['sawtooth', 0, 7, 1], ['square', -12, 0, .6]], cut:2500, s:.85}, 'Thick, full lead', 'edm house');
LD('Blip Lead', 'va', {o:[['square', 0, 0, 1]], a:.002, d:.12, s:.2, cut:3000, fe:1, fd:.05, r:.08}, 'Short bleepy lead', 'electro minimal');
LD('Laser Lead', 'va', {o:[['sawtooth', 0, -6, 1], ['sawtooth', 0, 6, 1]], pdip:[12, .06], cut:3500, s:.8}, 'Zappy pitch-drop start', 'edm electro');
LD('Dreamy Lead', 'va', {o:[['triangle', 0, -6, 1], ['sine', 12, 6, .4]], vib:[5, 15, .4], a:.05, s:.9, r:.3, cut:6000}, 'Soft, dreamy lead', 'dream pop ambient', {def:{rev:.35, dly:.2}});
LD('Hyper Lead', 'va', {o:[['pulse25', 0, -10, 1], ['sawtooth', 12, 10, .5]], cut:6000, s:.9, sat:.4}, 'Glossy, bright hyperpop lead', 'hyperpop pop');
LD('Wah Lead', 'va', {o:[['sawtooth', 0, 0, 1]], ft:'bandpass', cut:800, q:6, fe:2, fa:.08, fd:.2, s:.8}, 'Wah-wah lead', 'funk disco');
LD('Mellow Square Lead', 'va', {o:[['square', 0, 0, 1]], cut:1100, s:.85, vib:[5, 8, .3]}, 'Mellow square lead', 'lofi chill');
LD('Sync Lead', 'va', {o:[['sawtooth', 0, 0, 1], ['sawtooth', 19, 0, .6]], cut:4000, q:3, fe:1.5, fd:.3, s:.8, sat:.3}, 'Cutting sync-style lead', 'electro synthwave');
LD('Flute Lead', 'va', {o:[['sine', 0, 0, 1], ['triangle', 12, 0, .1]], nz:.15, nzf:2500, vib:[5, 15, .3], a:.06, s:.9, cut:5000}, 'Breathy flute-like lead', 'lofi trap pop flute');

/* ---------------- Pads ---------------- */
const PD = (name, eng, p, desc, tags, o = {}) => add('Pads', eng, name, p, desc, tags, {def:{rev:.35}, ...o});
PD('Warm Pad', 'va', {o:[['sawtooth', 0, -7, 1], ['sawtooth', 0, 7, 1]], cut:900, q:.8, a:.6, d:1, s:.85, r:1.2, vib:[4, 4, 0]}, 'Warm, soft analog pad', 'chill ambient rnb');
PD('Supersaw Pad', 'va', {o:[['sawtooth', 0, 0, 1]], uni:7, us:28, cut:2500, a:.3, d:1, s:.9, r:1}, 'Huge, bright detuned pad', 'edm trance');
PD('Glass Pad', 'fm', {mr:2, i0:1.5, i1:1.2, id:1, a:.4, d:1, s:.9, r:1.2, det:6}, 'Glassy and shimmering', 'ambient pop');
PD('String Pad', 'va', {o:[['sawtooth', 0, -8, 1], ['sawtooth', 0, 8, 1], ['sawtooth', 12, 0, .4]], cut:1800, a:.5, s:.9, r:.9, vib:[5, 6, .3]}, 'Lush string ensemble', 'cinematic pop strings');
PD('Dark Pad', 'va', {o:[['sawtooth', -12, 0, 1], ['triangle', 0, 6, .8]], cut:400, a:1, s:.9, r:1.5}, 'Dark and brooding', 'dark ambient trap');
PD('Airy Pad', 'va', {o:[['triangle', 0, 0, 1]], nz:.35, nzf:4000, cut:3000, a:.8, s:.9, r:1.5}, 'Breathy and airy', 'ambient chill');
PD('Sweep Pad', 'va', {o:[['sawtooth', 0, -9, 1], ['sawtooth', 0, 9, 1]], cut:300, fe:3, fa:2, fd:3, fs:.5, a:.2, s:.9, r:1.2}, 'Slowly opening filter sweep', 'trance ambient');
PD('Square Pad', 'va', {o:[['square', 0, -5, 1], ['square', 0, 5, 1]], cut:1200, a:.3, s:.9, r:1}, 'Hollow retro pad', 'synthwave 80s');
PD('Tape Pad', 'va', {o:[['triangle', 0, -12, 1], ['triangle', 0, 12, 1]], vib:[.8, 25, 0], vlp:1800, a:.4, s:.9, r:1.2}, 'Wobbly tape pad', 'lofi vaporwave');
PD('Ambient Pad', 'va', {o:[['sine', 0, 0, 1], ['sine', 7, 0, .4], ['sine', 12, 0, .3]], a:1.5, s:1, r:2, cut:5000}, 'Soft evolving drone', 'ambient meditation', {def:{rev:.5}});
PD('Organ Pad', 'organ', {db:[8, 0, 8, 0, 0, 0, 0, 0, 0], a:.3, r:.6, vib:[5.5, 6]}, 'Soft organ pad', 'gospel soul');
PD('Pulse Pad', 'va', {o:[['pulse25', 0, -8, 1], ['pulse25', 0, 8, 1]], cut:2000, trem:[4, .15], a:.4, s:.9, r:1}, 'Shimmering pulse pad', 'synthwave');
PD('Gentle Pad', 'va', {o:[['triangle', 0, 0, 1]], uni:5, us:20, cut:3000, a:.5, s:.9, r:1.2}, 'Gentle, wide pad', 'pop chill');
PD('Trance Pad', 'va', {o:[['sawtooth', 0, 0, 1]], uni:7, us:40, cut:5000, a:.05, s:.9, r:.6}, 'Bright pad that works with gates', 'trance edm');
PD('Vapor Pad', 'va', {o:[['sawtooth', 0, -10, 1], ['sawtooth', 0, 10, 1]], cut:700, vib:[.5, 20, 0], a:.6, s:.9, r:2}, 'Hazy vaporwave pad', 'vaporwave chill');
PD('Bell Pad', 'fm', {mr:3.5, i0:2, i1:.4, id:.6, a:.05, d:2, s:.5, r:1.5}, 'Bell attack fading into a pad', 'ambient pop');
PD('Cinematic Pad', 'va', {o:[['sawtooth', 0, -6, 1], ['sawtooth', -12, 6, 1], ['sine', 12, 0, .3]], cut:600, a:1.2, s:1, r:2.5}, 'Wide film-score pad', 'cinematic epic', {def:{rev:.5}});
PD('Shimmer Pad', 'va', {o:[['sine', 12, 0, .6], ['triangle', 0, 0, 1]], trem:[6, .2], a:.8, s:.9, r:1.5, cut:7000}, 'Sparkling high shimmer', 'ambient dream pop');
PD('Dream Pad', 'fm', {mr:1, i0:.8, i1:.6, id:1, a:.7, s:.95, r:1.6, det:9, vib:[4, 5, .5]}, 'Dreamy, soft FM pad', 'dream pop chill');
PD('Wind Pad', 'va', {o:[], nz:1, ft:'bandpass', cut:900, q:3, wob:[8, 1.5], a:.8, s:1, r:1.5}, 'Windy noise texture', 'ambient cinematic');
PD('Mellow Pad', 'va', {o:[['triangle', 0, -5, 1], ['triangle', 0, 5, 1]], cut:1500, a:.5, s:.9, r:1.2}, 'Mellow and round', 'lofi rnb');
PD('80s Pad', 'va', {o:[['sawtooth', 0, -12, 1], ['pulse25', 0, 12, .8]], cut:1400, vib:[5, 8, .5], a:.25, s:.9, r:1}, 'Shiny 80s pad', 'synthwave 80s');
PD('Choir Pad', 'vox', {v:'a', uni:5, us:15, a:.6, s:.9, r:1.2, vib:[5, 10, .2]}, 'Soft synth-choir pad', 'cinematic gospel ambient choir');
PD('Strings Swell', 'va', {o:[['sawtooth', 0, -10, 1], ['sawtooth', 0, 10, 1]], cut:1600, a:1.5, s:1, r:1.5, vib:[5, 6, .8]}, 'Slow swelling strings', 'cinematic ballad strings');

/* ---------------- Keys ---------------- */
const KY = one('Keys'), EP = 'electric piano ep';
KY('Tine Piano', 'fm', {mr:1, i0:1.5, i1:.3, id:.5, m2:[14, 1.2, 0, .03], a:.002, d:2.5, s:.25, r:.3, vs:.6}, 'Classic electric piano with a bell-like tine', EP + ' soul rnb neo-soul');
KY('Mellow EP', 'fm', {mr:1, i0:.8, i1:.2, id:.5, m2:[14, .5, 0, .03], a:.002, d:2.5, s:.25, r:.3, vlp:3000}, 'Soft, warm electric piano', EP + ' lofi chill');
KY('Bright EP', 'fm', {mr:1, i0:2.6, i1:.5, id:.4, m2:[14, 1.6, 0, .03], a:.002, d:2.2, s:.25, r:.3}, 'Bright, bell-heavy electric piano', EP + ' pop');
KY('Reed Piano', 'fm', {mr:1, i0:3.2, i1:1.2, id:.18, a:.002, d:1.8, s:.3, r:.25, sat:.35, vhp:150}, 'Reedy, barky electric piano', EP + ' funk soul');
KY('Digital Piano', 'fm', {mr:1, i0:3, i1:.5, id:.4, m2:[14, .8, 0, .02], det:3, a:.002, d:1.5, s:.15, r:.3}, 'Glassy 80s digital piano', '80s pop ballad');
KY('Felt Piano', 'modal', {m:[[1, 1, 2.5], [2.001, .5, 1.8], [3.003, .3, 1.2], [4.006, .18, .8], [5.01, .1, .5]], st:.12, sf:900, sd:.02, det:1.5, gate:1, r:.25, vlp:3500}, 'Soft, felted piano', 'piano lofi ambient sad');
KY('Bright Piano', 'modal', {m:[[1, 1, 2.2], [2.002, .6, 1.6], [3.005, .45, 1.1], [4.01, .3, .8], [5.02, .2, .55], [6.03, .12, .4]], st:.3, sf:2500, sd:.015, det:2, gate:1, r:.2}, 'Bright piano-like tone', 'piano pop ballad');
KY('Toy Piano', 'modal', {m:[[1, 1, .8], [3.2, .35, .3], [6.8, .2, .15]], st:.25, sf:4000, gate:1, r:.1}, 'Tinkly toy piano', 'piano lofi playful');
KY('Drawbar Organ', 'organ', {db:[8, 8, 8, 0, 0, 0, 0, 0, 0], click:.3, vib:[6.5, 10]}, 'Full drawbar organ', 'organ soul rock gospel');
KY('Gospel Organ', 'organ', {db:[8, 8, 8, 8, 0, 0, 0, 0, 8], perc:[2, .5, .3], trem:[6, .25], click:.2}, 'Gospel organ with a rotary swirl', 'organ gospel church soul');
KY('Jazz Organ', 'organ', {db:[8, 8, 8, 0, 0, 0, 0, 0, 0], perc:[3, .7, .25], click:.25, vib:[6.5, 8]}, 'Percussive jazz organ', 'organ jazz blues');
KY('Church Organ', 'organ', {db:[8, 4, 8, 6, 4, 6, 0, 4, 6], a:.05, r:.3}, 'Pipe-style church organ', 'organ church cinematic', {def:{rev:.45}});
KY('Rock Organ', 'organ', {db:[8, 8, 8, 8, 8, 8, 8, 8, 8], click:.3, sat:.5, trem:[6.5, .2]}, 'Overdriven full organ', 'organ rock blues');
KY('Funk Clav', 'va', {o:[['pulse12', 0, 0, 1], ['pulse25', 0, 0, .4]], ft:'bandpass', cut:1500, q:2, fe:2, fd:.1, a:.001, d:.3, s:.2, r:.05}, 'Funky, clicky clav', 'funk disco clavinet');
KY('Harpsi', 'ks', {dec:1.5, br:.9, damp:.3, pk:.1, lvl:.5, gate:1, r:.15}, 'Plucked harpsichord-style keys', 'baroque classical harpsichord');
KY('Lo-Fi Keys', 'fm', {mr:1, i0:1.2, i1:.3, id:.5, m2:[14, .6, 0, .03], a:.002, d:2, s:.25, r:.3, vib:[3, 18, 0], crush:8, vlp:2200}, 'Wobbly, dusty keys', 'lofi chill hip hop ' + EP);
KY('Poly Synth Keys', 'va', {o:[['sawtooth', 0, 0, 1], ['square', 12, 0, .3]], cut:1800, a:.003, d:.6, s:.4, r:.25}, 'Bright synth keys', 'synthwave house pop');
KY('Chorus EP', 'fm', {mr:1, i0:1.4, i1:.3, id:.5, m2:[14, 1, 0, .03], det:8, trem:[4.5, .2], a:.002, d:2.4, s:.25, r:.3}, 'Shimmery, chorused electric piano', EP + ' neo-soul rnb');
KY('Dark EP', 'fm', {mr:1, i0:1.2, i1:.3, id:.5, m2:[14, .5, 0, .03], a:.002, d:2.4, s:.25, r:.3, vlp:1200}, 'Dark, muted electric piano', EP + ' lofi dark');
KY('Electric Grand', 'fm', {mr:1, i0:2, i1:.25, id:.35, m2:[3, .5, 0, .2], det:2, a:.002, d:1.8, s:.1, r:.25}, 'Bright electric-grand style', '80s pop ballad piano');
KY('Accordion', 'va', {o:[['sawtooth', 0, -6, 1], ['sawtooth', 0, 6, 1], ['square', 12, 0, .4]], cut:2500, q:1, a:.03, s:.9, r:.08, trem:[5.5, .1]}, 'Reedy squeezebox', 'folk french world');
KY('Harmonium', 'va', {o:[['pulse25', 0, 0, 1], ['pulse25', 12, 3, .5]], cut:2000, a:.06, s:.95, r:.15}, 'Breathy pumped reed', 'indian folk');
KY('Soft Synth Keys', 'va', {o:[['triangle', 0, 0, 1], ['sine', 12, 0, .3]], cut:2500, a:.004, d:.8, s:.3, r:.3}, 'Gentle synth keys', 'pop chill');

/* ---------------- Plucks ---------------- */
const PL = one('Plucks');
PL('Nylon Guitar', 'ks', {dec:2, br:.4, damp:.5, pk:.18, lvl:.5, gate:1, r:.12}, 'Soft nylon-string pluck', 'guitar acoustic latin lofi');
PL('Steel Guitar', 'ks', {dec:3, br:.75, damp:.45, pk:.12, lvl:.5, gate:1, r:.12}, 'Bright steel-string pluck', 'guitar acoustic folk pop');
PL('Muted Guitar', 'ks', {dec:.35, br:.4, damp:.6, lvl:.55, gate:1, r:.05}, 'Palm-muted pluck', 'guitar funk indie');
PL('Clean Guitar', 'ks', {dec:2.2, br:.55, damp:.48, pk:.2, bod:2500, lvl:.5, gate:1, r:.1}, 'Clean electric guitar', 'guitar rnb pop');
PL('Crunch Guitar', 'ks', {dec:2.5, br:.6, damp:.45, pk:.15, lvl:.5, gate:1, r:.1, sat:.6, vlp:4000}, 'Overdriven guitar pluck', 'guitar rock emo trap');
PL('Harp', 'ks', {dec:3.5, br:.5, damp:.5, pk:.35, lvl:.5}, 'Harp string', 'harp cinematic fantasy');
PL('Koto Pluck', 'ks', {dec:1.8, br:.8, damp:.4, pk:.1, lvl:.5}, 'Bright plucked zither', 'asian world');
PL('Twang Pluck', 'ks', {dec:1, br:.9, damp:.35, lvl:.5}, 'Twangy and bright', 'country folk banjo');
PL('Buzz Pluck', 'ks', {dec:2.5, br:.8, damp:.4, lvl:.5, sat:.4}, 'Buzzy, sitar-like', 'world psychedelic sitar');
PL('Synth Pluck', 'va', {o:[['sawtooth', 0, -5, 1], ['sawtooth', 0, 5, 1]], cut:400, q:2, fe:4, fd:.12, a:.002, d:.3, s:0, r:.2}, 'Classic EDM pluck', 'edm house trance');
PL('Future Pluck', 'va', {o:[['sawtooth', 0, 0, 1]], uni:5, us:20, cut:600, fe:3.5, fd:.15, a:.002, d:.35, s:0, r:.2}, 'Wide future-bass pluck', 'future bass edm', {def:{rev:.25}});
PL('Bell Pluck', 'fm', {mr:4, i0:3, i1:0, id:.15, a:.001, d:.6, s:0, r:.3}, 'Bell-like pluck', 'pop trap');
PL('Soft Pluck', 'va', {o:[['triangle', 0, 0, 1]], cut:1200, fe:2, fd:.1, a:.002, d:.25, s:0, r:.15}, 'Soft, round pluck', 'lofi chill');
PL('Square Pluck', 'va', {o:[['square', 0, 0, 1]], cut:800, fe:3, fd:.08, a:.002, d:.25, s:0, r:.12}, 'Hollow square pluck', 'synthwave');
PL('Chip Pluck', 'va', {o:[['pulse25', 0, 0, 1]], cut:8000, a:.001, d:.15, s:0, r:.05}, 'Retro game blip', 'chiptune 8-bit game');
PL('Lo-Fi Pluck', 'ks', {dec:1.2, br:.3, damp:.55, lvl:.5, crush:8, vlp:2500}, 'Dusty, muted pluck', 'lofi chill');
PL('Stab Pluck', 'va', {o:[['sawtooth', 0, 0, 1]], uni:7, us:30, cut:1500, fe:2, fd:.1, a:.002, d:.2, s:0, r:.12}, 'Short trance stab', 'trance edm');
PL('Dub Pluck', 'va', {o:[['sawtooth', 0, 0, 1]], cut:900, fe:2, fd:.06, a:.002, d:.18, s:0, r:.1}, 'Dubby echo pluck', 'dub techno', {def:{dly:.4, rev:.2}});
PL('Water Pluck', 'va', {o:[['sine', 0, 0, 1]], pdip:[12, .05], cut:6000, a:.001, d:.25, s:0, r:.1}, 'Bubbly water-drop pluck', 'ambient chill');
PL('Glass Pluck', 'fm', {mr:7, i0:2, i1:0, id:.1, a:.001, d:.5, s:0, r:.2}, 'Glassy pluck', 'ambient pop');
PL('Arp Pluck', 'va', {o:[['sawtooth', 0, 0, 1], ['square', 12, 0, .3]], cut:700, fe:3, fd:.07, a:.002, d:.2, s:0, r:.1}, 'Tight arpeggio pluck', 'trance synthwave arp');
PL('Analog Pluck', 'va', {o:[['sawtooth', 0, 0, 1]], cut:300, q:6, fe:4.5, fd:.09, a:.002, d:.3, s:0, r:.12}, 'Resonant analog pluck', 'synthwave electro');
PL('Rubber Pluck', 'va', {o:[['triangle', 0, 0, 1], ['square', 0, 0, .2]], pdip:[-3, .03], cut:2000, fe:1.5, fd:.08, d:.25, s:0}, 'Rubbery, bouncy pluck', 'pop funk');
PL('Mallet Pluck', 'fm', {mr:4, i0:1.2, i1:0, id:.08, d:.4, s:0, r:.15}, 'Soft mallet-like pluck', 'house pop');

/* ---------------- Mallets & Bells ---------------- */
const MB = one('Mallets & Bells');
MB('Marimba', 'modal', {m:[[1, 1, .5], [3.93, .3, .12], [10.7, .08, .04]], st:.15, sf:2000}, 'Warm wooden marimba', 'marimba afro house tropical');
MB('Vibraphone', 'modal', {m:[[1, 1, 1.6], [3.98, .25, .6], [10.6, .05, .2]], trem:[5.5, .35], st:.1, sf:3000}, 'Vibes with tremolo', 'vibes jazz lofi');
MB('Glockenspiel', 'modal', {m:[[1, 1, 1.2], [2.76, .45, .6], [5.4, .25, .3]], st:.2, sf:6000}, 'Bright metal bars', 'glockenspiel cinematic pop', {root:84});
MB('Kalimba', 'modal', {m:[[1, 1, .7], [3, .15, .2], [5.5, .1, .08]], st:.2, sf:1500}, 'Thumb piano', 'kalimba afro lofi');
MB('Music Box', 'modal', {m:[[1, 1, 1.8], [3, .2, .5], [6.1, .12, .2]], st:.1, sf:5000}, 'Delicate music box', 'music box lullaby', {root:84});
MB('Steel Pan', 'modal', {m:[[1, 1, .8], [2, .55, .5], [3, .25, .35], [4.02, .15, .2]], st:.1, sf:2000, det:3}, 'Caribbean steel drum', 'steel pan tropical calypso');
MB('Tubular Bell', 'modal', {m:[[1, 1, 3], [2.76, .6, 2], [5.4, .4, 1.4], [8.93, .25, .8]], st:.15, sf:2000}, 'Big chime bell', 'cinematic church chimes', {root:60});
MB('Crystal Bell', 'fm', {mr:3.5, i0:2, i1:0, id:.8, a:.001, d:3, s:0, r:1}, 'Crystal-clear bell', 'ambient pop');
MB('Celesta', 'modal', {m:[[1, 1, .8], [4, .15, .3]], st:.1, sf:4000}, 'Sweet, tinkly celesta', 'cinematic fantasy christmas', {root:84});
MB('Xylophone', 'modal', {m:[[1, 1, .25], [3, .4, .1], [6.3, .1, .05]], st:.35, sf:4000}, 'Hard, bright xylophone', 'cartoon playful', {root:84});
MB('FM Bell', 'fm', {mr:1.4, i0:4, i1:0, id:.6, a:.001, d:2, s:0, r:.8}, 'Clangy digital bell', '80s trap');
MB('Church Bell', 'modal', {m:[[.5, .6, 3], [1, 1, 2.5], [1.19, .6, 2], [1.5, .5, 1.5], [2, .3, 1]], st:.2, sf:1500}, 'Big resonant bell', 'church cinematic', {root:60});
MB('Gamelan', 'modal', {m:[[1, 1, 1.2], [2.76, .5, .8], [4.3, .3, .5]], st:.2, sf:2500, det:4}, 'Gong-chime with shimmer', 'world asian ambient');
MB('Tiny Bell', 'fm', {mr:5.01, i0:1, i1:0, id:.3, a:.001, d:1, s:0, r:.4}, 'Tiny high bell', 'christmas ambient', {root:96});
MB('Hand Bell', 'fm', {mr:2.01, i0:1, i1:.2, id:1, a:.001, d:2, s:.1, r:.8}, 'Soft hand bell', 'christmas church');
MB('Soft Mallet', 'modal', {m:[[1, 1, .9], [4, .08, .2]], st:.05, sf:1500, vlp:3000}, 'Felted soft mallet', 'ambient lofi');
MB('Singing Bowl', 'modal', {m:[[1, 1, 6], [2.71, .5, 4], [5.15, .3, 2.5]], st:.05, sf:1000, det:2}, 'Long singing bowl', 'meditation ambient', {root:60});
MB('Mallet Synth', 'fm', {mr:4, i0:1.5, i1:0, id:.2, a:.001, d:.8, s:0, r:.3}, 'Synth mallet', 'house electronic');
MB('Lo-Fi Marimba', 'modal', {m:[[1, 1, .5], [3.93, .3, .12]], st:.15, sf:2000, crush:8, vlp:2500}, 'Dusty marimba', 'lofi marimba');
MB('Bright Vibes', 'modal', {m:[[1, 1, 1.8], [3.98, .35, .7], [10.6, .08, .25]], st:.15, sf:4000}, 'Vibes without tremolo', 'vibes jazz lofi');
MB('Wood Chime', 'modal', {m:[[1, 1, .3], [2.7, .3, .1]], st:.3, sf:2500}, 'Hollow wooden chime', 'world ambient', {root:79});

/* ---------------- Strings & Brass ---------------- */
const SB = one('Strings & Brass'), ENS = {o:[['sawtooth', 0, -9, 1], ['sawtooth', 0, 9, 1], ['sawtooth', -12, 0, .4]], cut:2200, kt:.5, d:.5, s:.9, vib:[5.2, 8, .3]};
SB('Strings Ensemble', 'va', {...ENS, a:.35, r:.6}, 'Lush synth strings', 'strings cinematic pop', {def:{rev:.35}});
SB('Slow Strings', 'va', {...ENS, a:1.2, r:1.2}, 'Slow-swelling strings', 'strings cinematic ballad', {def:{rev:.4}});
SB('Staccato Strings', 'va', {o:[['sawtooth', 0, -9, 1], ['sawtooth', 0, 9, 1]], cut:2500, a:.01, d:.15, s:.2, r:.1}, 'Short, punchy strings', 'strings cinematic pop');
SB('Pizzicato', 'ks', {dec:.5, br:.5, damp:.5, pk:.3, lvl:.5}, 'Plucked strings', 'strings orchestral');
SB('Low Solo String', 'va', {o:[['sawtooth', 0, 0, 1]], cut:1200, a:.12, s:.95, r:.3, vib:[5, 10, .4], nz:.03}, 'Warm, low bowed tone', 'strings cinematic sad cello', {root:48});
SB('Solo String', 'va', {o:[['sawtooth', 0, 0, 1]], cut:3000, a:.08, s:.95, r:.25, vib:[5.8, 15, .3]}, 'Expressive high bowed tone', 'strings violin', {root:72});
SB('Brass Section', 'va', {o:[['sawtooth', 0, -5, 1], ['sawtooth', 0, 5, 1]], cut:500, q:1, fe:2.5, fa:.05, fd:.25, fs:.4, a:.03, s:.9, r:.15}, 'Punchy synth brass', 'brass funk 80s cinematic');
SB('Brass Stab', 'va', {o:[['sawtooth', 0, -5, 1], ['sawtooth', 0, 5, 1]], cut:500, fe:3, fa:.01, fd:.15, a:.005, d:.2, s:.3, r:.1}, 'Short brass stab', 'brass funk disco');
SB('Soft Horn', 'va', {o:[['sawtooth', 0, 0, 1]], cut:600, fe:1, fa:.1, fd:.3, a:.08, s:.9, r:.2, vlp:2000}, 'Mellow horn', 'brass cinematic horn');
SB('Bright Horn', 'va', {o:[['sawtooth', 0, 0, 1]], cut:1500, q:2, fe:2, fa:.03, fd:.2, fs:.3, a:.02, s:.9, r:.12, vib:[5.5, 10, .4]}, 'Bright, trumpet-like horn', 'brass latin ska trumpet', {root:72});
SB('Flute', 'va', {o:[['sine', 0, 0, 1], ['triangle', 0, 0, .2]], nz:.12, nzf:3000, cut:4000, a:.06, s:.9, r:.15, vib:[5, 12, .3]}, 'Breathy flute', 'flute trap lofi', {root:72});
SB('Pan Flute', 'va', {o:[['sine', 0, 0, 1]], nz:.3, nzf:2200, a:.04, s:.9, r:.12, vib:[5, 8, .25], cut:5000}, 'Breathy pan flute', 'world andes flute', {root:72});
SB('Reed Wind', 'va', {o:[['square', 0, 0, 1]], cut:1800, a:.04, s:.9, r:.1, vib:[5, 6, .3]}, 'Woody reed tone', 'clarinet jazz woodwind');
SB('Ocarina', 'va', {o:[['sine', 0, 0, 1], ['sine', 12, 0, .08]], nz:.05, nzf:3000, a:.03, s:.95, r:.1, vib:[5, 8, .2], cut:6000}, 'Soft clay whistle', 'game fantasy', {root:72});
SB('Orchestra Hit', 'va', {o:[['sawtooth', 0, -6, 1], ['sawtooth', 0, 6, 1]], ch:[0, 7, 12, 16, 19], nz:.3, cut:3000, fe:1.5, fd:.15, a:.002, d:.35, s:0, r:.15}, 'Classic orchestral stab', 'orchestra hit 80s hip hop');
SB('Tremolo Strings', 'va', {o:[['sawtooth', 0, -8, 1], ['sawtooth', 0, 8, 1]], cut:2200, a:.15, s:.9, r:.4, trem:[12, .6]}, 'Shivering tremolo strings', 'strings horror cinematic');

/* ---------------- Chords & Stabs (one key plays a whole chord) ---------------- */
const CS = one('Chords & Stabs'), STAB = {o:[['sawtooth', 0, -6, 1], ['sawtooth', 0, 6, 1]], cut:1500, fe:1.5, fd:.15, a:.003, d:.25, s:.2, r:.15};
CS('Minor Stab', 'va', {...STAB, ch:[0, 3, 7]}, 'Minor chord stab: one key plays a whole chord', 'chord stab house');
CS('Major Stab', 'va', {...STAB, ch:[0, 4, 7]}, 'Major chord stab: one key plays a whole chord', 'chord stab house');
CS('House Organ Chord', 'organ', {db:[8, 8, 8, 8, 0, 0, 0, 0, 0], ch:[0, 3, 7, 10], a:.002, r:.08, click:.3}, '90s house organ minor 7 chord', 'chord house 90s organ');
CS('Rave Stab', 'va', {o:[['sawtooth', 0, 0, 1]], uni:5, us:25, ch:[0, 7, 12], cut:3000, a:.002, d:.3, s:.3, r:.15, sat:.3}, 'Big rave stab', 'chord rave hardcore 90s');
CS('Dub Chord', 'va', {o:[['sawtooth', 0, 0, 1], ['square', 0, 5, .5]], ch:[0, 3, 7, 10], cut:800, q:2, fe:2, fd:.08, a:.002, d:.2, s:0, r:.1}, 'Dub-techno minor 7 chord', 'chord dub techno deep', {def:{dly:.4, rev:.3}});
CS('Maj7 Keys Chord', 'fm', {mr:1, i0:1.5, i1:.3, id:.5, m2:[14, 1, 0, .03], ch:[0, 4, 7, 11], a:.002, d:2, s:.25, r:.3}, 'Major 7 electric piano chord', 'chord neo-soul rnb jazz');
CS('Minor 7 Pad Chord', 'va', {o:[['sawtooth', 0, -7, 1], ['sawtooth', 0, 7, 1]], ch:[0, 3, 7, 10], cut:1000, a:.3, s:.9, r:1}, 'Lush minor 7 pad chord', 'chord ambient rnb', {def:{rev:.35}});
CS('Future Chord', 'va', {o:[['sawtooth', 0, 0, 1]], uni:5, us:30, ch:[0, 4, 7, 11, 14], cut:2500, a:.01, s:.9, r:.2}, 'Wide future-bass chord', 'chord future bass');
CS('Detroit Chord', 'va', {o:[['sawtooth', 0, 0, 1]], ch:[0, 3, 7, 10, 14], cut:1200, fe:1.5, fd:.2, a:.003, d:.4, s:.3, r:.2}, 'Deep minor 9 stab', 'chord detroit techno deep house', {def:{dly:.25}});
CS('Sus Stab', 'va', {...STAB, ch:[0, 5, 7]}, 'Suspended, open stab', 'chord stab');
CS('Power Chord', 'va', {o:[['sawtooth', 0, -6, 1], ['sawtooth', 0, 6, 1]], ch:[0, 7, 12], cut:3000, s:.9, sat:.7}, 'Distorted power chord', 'chord rock punk guitar');
CS('Gospel Chord', 'organ', {db:[8, 8, 8, 8, 0, 0, 0, 0, 8], ch:[0, 4, 7, 11, 14], trem:[6, .2]}, 'Major 9 gospel organ chord', 'chord gospel church');
CS('Lo-Fi Chord', 'fm', {mr:1, i0:1.2, i1:.3, id:.5, m2:[14, .6, 0, .03], ch:[0, 3, 7, 10], a:.002, d:2, s:.25, r:.3, vib:[3, 15, 0], vlp:2000}, 'Dusty minor 7 keys chord', 'chord lofi chill');
CS('Tension Stab', 'va', {...STAB, ch:[0, 3, 6, 9]}, 'Tense diminished stab', 'chord horror cinematic');

/* ---------------- Vox (synthesized vowels, no real singers) ---------------- */
const VX = (name, p, desc, tags, o) => add('Vox', 'vox', name, p, desc, tags, o);
VX('Vox Ah', {v:'a'}, "Sung 'ah' vowel", 'vocal vox voice');
VX('Vox Oo', {v:'u'}, "Sung 'oo' vowel", 'vocal vox voice');
VX('Vox Ee', {v:'i'}, "Sung 'ee' vowel", 'vocal vox voice');
VX('Vox Oh', {v:'o'}, "Sung 'oh' vowel", 'vocal vox voice');
VX('Vox Eh', {v:'e'}, "Sung 'eh' vowel", 'vocal vox voice');
VX('Synth Choir', {v:'a', uni:5, us:15, a:.6, s:.9, r:1.2, vib:[5, 10, .2]}, 'Soft synth choir', 'choir vocal cinematic gospel', {def:{rev:.4}});
VX('Dark Choir', {v:'o', uni:5, us:12, sh:.85, a:.8, s:.9, r:1.4}, 'Low, dark choir', 'choir dark cinematic', {def:{rev:.45}});
VX('Vox Chop', {v:'e', a:.002, d:.12, s:0, r:.05}, 'Short chopped vocal blip', 'vocal chop house future');
VX('Robot Vox', {v:'a', src:'square', vib:null, sat:.3}, 'Robotic monotone voice', 'robot vocoder electro');
VX('Airy Vox', {v:'a', sh:1.18, nz:.2}, 'Breathy, higher voice', 'vocal pop ambient');
VX('Vox Pluck', {v:'a', a:.002, d:.3, s:0, r:.1}, 'Plucky vocal tone', 'vocal chop pop');
VX('Hum', {v:'m', a:.08}, 'Soft hummed tone', 'vocal hum ambient');
VX('Whisper Pad', {v:'a', src:'none', nz:1, a:.5, s:.9, r:1}, 'Breathy whisper texture', 'ambient horror', {def:{rev:.4}});

/* ---------------- FX ---------------- */
const FX = (name, p, desc, tags) => add('FX', 'fx', name, p, desc, tags);
FX('Noise Riser', {k:'riser', len:4, f1:400, f2:9000, q:1.2}, 'White-noise build, 1 bar', 'riser build up transition');
FX('Long Riser', {k:'riser', len:8, f1:300, f2:10000, q:1.2}, 'White-noise build, 2 bars', 'riser build up transition');
FX('Synth Riser', {k:'riser', len:8, f1:500, f2:8000, nl:.4, saw:.6, up:12}, 'Pitch-rising synth build, 2 bars', 'riser build up edm');
FX('Quick Riser', {k:'riser', len:2, f1:800, f2:12000, q:1}, 'Short swoosh up, half a bar', 'riser fill transition');
FX('Snare Roll Build', {k:'roll', len:8}, 'Accelerating snare roll, 2 bars', 'build up snare roll edm');
FX('Noise Downlifter', {k:'down', len:4, f1:9000, f2:300, q:1.2}, 'Falling noise sweep, 1 bar', 'downlifter transition');
FX('Synth Downer', {k:'down', len:4, f1:6000, f2:300, nl:.4, saw:.6, up:-12}, 'Falling synth sweep, 1 bar', 'downlifter transition');
FX('Sub Drop', {k:'subdrop', len:4, f1:120, f2:28}, 'Sub-bass pitch drop, 1 bar', 'sub drop trap edm');
FX('Boom Drop', {k:'impact', f1:150, f2:30, pd:.4, d:3, nl:.6, sub:1}, 'Booming hit with a sub drop', 'impact drop trap cinematic');
FX('Impact', {k:'impact', f1:120, f2:35, pd:.15, d:2.5, nl:.7}, 'Big cinematic hit', 'impact hit cinematic trailer');
FX('Dark Impact', {k:'impact', f1:90, f2:30, pd:.2, d:3, nl:.5, vlp:1500}, 'Dark, muffled hit', 'impact cinematic dark');
FX('Clang Impact', {k:'impact', f1:120, f2:40, pd:.15, d:2.2, nl:.4, ml:.6}, 'Hit with a metal clang', 'impact metal cinematic');
FX('Explosion', {k:'explode', d:2.5}, 'Noisy explosion', 'explosion impact game');
FX('Whoosh', {k:'whoosh', len:1.5, f1:500, f2:6000}, 'Fast whoosh', 'whoosh transition swoosh');
FX('Filter Sweep', {k:'sweep', len:8, f1:200, f2:8000, q:6}, 'Resonant noise sweep up and down, 2 bars', 'sweep transition');
FX('Zap', {k:'zap', f1:3000, f2:80, d:.15, w:'square'}, 'Laser zap', 'zap laser game');
FX('Laser', {k:'zap', f1:5000, f2:200, d:.4, w:'sawtooth'}, 'Long laser pew', 'laser zap sci-fi');
FX('Blip', {k:'zap', f1:1500, f2:1400, d:.05, w:'square'}, 'Tiny blip', 'blip ui game');
FX('Bubble', {k:'zap', f1:300, f2:1500, d:.08, w:'sine'}, 'Bubble pop', 'bubble water cartoon');
FX('Reverse Crash', {k:'revcym', len:4}, 'Reverse cymbal swell, 1 bar', 'reverse crash cymbal transition');
FX('Reverse Swell', {k:'revcym', len:2, ml:0}, 'Reversed noise swell, half a bar', 'reverse swell transition');
FX('Vinyl Crackle', {k:'vinyl', len:16}, 'Record crackle texture, 4 bars', 'vinyl crackle lofi texture');
FX('Tape Hiss', {k:'hiss', len:16}, 'Soft hiss bed, 4 bars', 'hiss noise texture lofi');
FX('Glitch', {k:'glitch', len:2, seed:3}, 'Stuttery glitch burst', 'glitch stutter edm');
FX('Siren', {k:'siren', len:4, f1:600, f2:1300, rate:2.5}, 'Dancehall-style siren', 'siren dancehall reggae');
FX('Party Horn', {k:'horn', len:1}, 'Synth horn blast', 'horn dancehall reggaeton');
FX('Spinback', {k:'spin', len:2}, 'Record spinback rewind', 'rewind spinback dj');
FX('Coin', {k:'coin'}, 'Game coin pickup', 'game 8-bit chiptune');
FX('Power Up', {k:'power'}, 'Game power-up arpeggio', 'game 8-bit chiptune');
FX('Alarm', {k:'siren', len:2, f1:900, f2:1100, rate:8, w:'square'}, 'Fast alarm warble', 'alarm siren');

/* loudness: per-sound gains measured by rendering every sound and matching levels (see the test notes) */
const G = /*GAINS*/{"punchy-kick":1.094,"short-punchy-kick":1.129,"dirty-punchy-kick":0.9,"hard-punchy-kick":0.9,"boom-kick":1.084,"short-boom-kick":1.098,"dirty-boom-kick":0.9,"deep-house-kick":1.068,"dirty-deep-house-kick":0.9,"lo-fi-deep-house-kick":1.085,"techno-kick":0.9,"short-techno-kick":0.9,"long-techno-kick":0.9,"hardstyle-kick":0.898,"short-hardstyle-kick":0.898,"hard-kick":0.899,"lo-fi-hard-kick":0.663,"lo-fi-kick":1.126,"dirty-lo-fi-kick":0.851,"short-lo-fi-kick":1.147,"trap-kick":1.074,"dirty-trap-kick":0.9,"hard-trap-kick":0.9,"boom-bap-kick":0.9,"lo-fi-boom-bap-kick":0.892,"dirty-boom-bap-kick":0.815,"sub-kick":1.056,"short-sub-kick":1.058,"click-kick":1.055,"dirty-click-kick":0.9,"acoustic-kick":1.039,"short-acoustic-kick":0.947,"machine-kick":1.085,"short-machine-kick":1.107,"dirty-machine-kick":0.9,"lo-fi-machine-kick":1.071,"rumble-kick":0.665,"afro-kick":1.101,"dirty-afro-kick":0.9,"blown-kick":0.9,"short-blown-kick":0.9,"soft-kick":1.039,"long-soft-kick":1.038,"bouncy-kick":1.084,"garage-kick":1.084,"big-room-kick":0.9,"short-big-room-kick":0.9,"psy-kick":0.9,"dub-kick":0.984,"classic-808":0.945,"dirty-classic-808":0.799,"short-classic-808":0.945,"short-808":0.969,"long-808":0.944,"dirty-long-808":0.8,"distorted-808":0.71,"punchy-808":0.957,"dirty-punchy-808":0.689,"sub-808":0.878,"tight-808":0.991,"drill-808":0.8,"dirty-drill-808":0.785,"phonk-808":0.8,"warm-808":0.672,"growl-808":0.8,"bouncy-808":0.952,"muted-808":0.863,"fuzz-808":0.764,"boom-808":0.948,"trap-808":0.8,"short-trap-808":0.8,"knock-808":0.793,"smooth-808":0.803,"triangle-808":0.948,"tight-snare":0.805,"dirty-tight-snare":0.579,"lo-fi-tight-snare":1.211,"fat-snare":0.58,"short-fat-snare":0.611,"dirty-fat-snare":0.551,"trap-snare":0.637,"dirty-trap-snare":0.563,"short-trap-snare":0.587,"lo-fi-snare":1.067,"dirty-lo-fi-snare":0.696,"boom-bap-snare":0.673,"short-boom-bap-snare":0.735,"rock-snare":0.589,"short-rock-snare":0.762,"machine-snare":0.723,"dirty-machine-snare":0.572,"lo-fi-machine-snare":1.224,"noise-snare":0.76,"short-noise-snare":0.825,"brush-snare":1.072,"clap-snare":0.766,"garage-snare":1.011,"dembow-snare":0.594,"break-snare":0.581,"short-break-snare":0.603,"piccolo-snare":0.798,"dirty-piccolo-snare":0.582,"deep-snare":0.774,"short-deep-snare":0.779,"snap-snare":0.78,"gated-snare":0.777,"dubstep-snare":0.558,"jungle-snare":0.85,"rim-snare":0.869,"tight-clap":2.001,"dirty-tight-clap":0.544,"big-clap":1.863,"lo-fi-big-clap":1.816,"trap-clap":1.347,"short-trap-clap":1.404,"dirty-trap-clap":0.513,"house-clap":1.679,"short-house-clap":2.3,"lo-fi-clap":2.094,"dirty-clap":0.542,"snap-clap":1.19,"machine-clap":2.045,"lo-fi-machine-clap":2.785,"crowd-clap":1.566,"reverb-clap":1.918,"soft-clap":1.959,"thin-clap":1.239,"finger-snap":1.603,"roomy-snap":1.134,"dry-snap":2.077,"side-stick":0.617,"rimshot":0.462,"tick-rim":0.642,"woody-rim":0.701,"square-rim":0.569,"lo-fi-rim":0.55,"knock":0.646,"machine-rim":0.496,"click":0.505,"trap-rim":0.567,"crisp-hat":2.18,"tight-crisp-hat":2.301,"dirty-crisp-hat":0.348,"lo-fi-crisp-hat":2.975,"trap-hat":1.472,"dirty-trap-hat":0.298,"soft-hat":1.286,"noise-hat":0.431,"tight-noise-hat":0.422,"lo-fi-noise-hat":0.793,"house-hat":1.741,"dirty-house-hat":0.347,"lo-fi-hat":2.776,"analog-hat":1.306,"tight-analog-hat":1.803,"tick-hat":2.706,"dark-hat":1.073,"pedal-hat":0.732,"bright-hat":1.968,"ringy-hat":2.425,"dirty-hat":0.35,"acoustic-hat":0.591,"shuffle-hat":1.058,"classic-open-hat":1.482,"short-classic-open-hat":1.586,"dirty-classic-open-hat":0.37,"long-open-hat":1.422,"house-open-hat":1.502,"dirty-house-open-hat":0.363,"lo-fi-house-open-hat":2.373,"trap-open-hat":2.009,"noise-open-hat":0.45,"lo-fi-open-hat":2.138,"dark-open-hat":1.136,"acoustic-open-hat":0.652,"sizzle-open-hat":1.084,"swell-open-hat":1.133,"disco-open-hat":0.956,"crash":0.578,"dark-crash":0.554,"short-crash":0.59,"big-crash":0.447,"ride":0.696,"ride-bell":0.492,"china":0.326,"splash":0.693,"lo-fi-crash":0.787,"noise-crash":0.37,"machine-ride":0.996,"sizzle-ride":0.645,"gong":0.849,"finger-cymbal":1.102,"floor-tom":0.818,"mid-tom":0.806,"high-tom":0.767,"machine-tom-low":0.833,"machine-tom-high":0.827,"synth-tom":0.843,"disco-tom":0.84,"rock-tom":0.7,"lo-fi-tom":0.802,"timpani":0.631,"taiko":0.7,"roto-tom":0.659,"conga-high":0.712,"conga-low":0.653,"conga-slap":0.662,"conga-mute":0.773,"bongo-high":0.672,"bongo-low":0.687,"timbale":0.499,"djembe-bass":0.776,"djembe-tone":0.735,"djembe-slap":0.65,"tabla-bend":0.786,"tabla-ring":0.588,"log-drum":0.65,"deep-log-drum":0.65,"woody-log-drum":0.65,"cowbell":0.897,"phonk-cowbell":0.417,"agogo-high":1.179,"agogo-low":1.204,"clave":1.567,"woodblock":1.392,"low-woodblock":1.393,"soft-shaker":0.576,"fast-shaker":0.582,"egg-shaker":0.651,"tambourine":0.26,"tambourine-shake":0.296,"cabasa":0.297,"guiro":1.077,"castanets":1.146,"shekere":0.515,"rain-stick":0.565,"triangle":0.875,"muted-triangle":1.083,"metal-hit":0.774,"pipe-hit":0.961,"glass-tink":1.071,"bottle":1.712,"hand-drum":0.691,"udu":0.767,"bucket":0.645,"blip-perc":0.791,"pop-perc":0.807,"whistle":0.703,"reese-bass":0.322,"acid-bass":0.366,"acid-square":0.286,"pluck-bass":2.041,"fm-bass":1.613,"wobble-bass":0.269,"slow-wobble-bass":0.269,"square-bass":1.199,"fat-mono-bass":0.441,"organ-bass":1.447,"80s-bass":1.968,"pure-sub":1.405,"growl-bass":0.273,"rubber-bass":1.703,"slap-bass":1.704,"finger-bass":1.961,"upright-bass":2.859,"donk-bass":2.43,"funk-bass":1.368,"garage-bass":1.318,"dub-bass":0.934,"distorted-bass":0.315,"techno-bass":0.454,"rolling-bass":1.271,"neuro-bass":0.282,"mellow-bass":1.763,"chip-bass":1.848,"saw-bass":1.884,"phat-bass":1.027,"sub-pluck":1.94,"hoover-bass":0.296,"muted-pick-bass":1.961,"electro-bass":1.633,"sine-bass":1.476,"supersaw-lead":0.734,"square-lead":0.719,"chip-lead":1.179,"soft-sine-lead":0.847,"saw-lead":0.758,"screamer-lead":0.18,"fm-lead":0.935,"whistle-lead":0.851,"trance-lead":0.242,"acid-lead":0.223,"brass-lead":0.668,"warble-lead":0.857,"theremin":0.829,"organ-lead":0.96,"hard-lead":0.163,"pulse-lead":1.085,"talk-lead":0.566,"bell-lead":0.897,"fat-lead":0.649,"blip-lead":1.07,"laser-lead":0.783,"dreamy-lead":0.946,"hyper-lead":0.201,"wah-lead":5.017,"mellow-square-lead":0.712,"sync-lead":0.213,"flute-lead":0.847,"warm-pad":0.58,"supersaw-pad":0.454,"glass-pad":0.626,"string-pad":0.616,"dark-pad":0.667,"airy-pad":0.886,"sweep-pad":0.572,"square-pad":0.33,"tape-pad":0.467,"ambient-pad":0.632,"organ-pad":0.769,"pulse-pad":0.575,"gentle-pad":0.483,"trance-pad":0.525,"vapor-pad":0.547,"bell-pad":0.743,"cinematic-pad":0.507,"shimmer-pad":0.763,"dream-pad":0.411,"wind-pad":3.342,"mellow-pad":0.472,"80s-pad":0.672,"choir-pad":0.708,"strings-swell":0.538,"tine-piano":0.68,"mellow-ep":0.727,"bright-ep":0.791,"reed-piano":0.163,"digital-piano":0.467,"felt-piano":0.731,"bright-piano":0.68,"toy-piano":0.976,"drawbar-organ":0.957,"gospel-organ":1.047,"jazz-organ":0.913,"church-organ":1.004,"rock-organ":0.2,"funk-clav":8.537,"harpsi":1.816,"lo-fi-keys":0.708,"poly-synth-keys":1.366,"chorus-ep":0.418,"dark-ep":0.699,"electric-grand":0.543,"accordion":0.721,"harmonium":0.835,"soft-synth-keys":0.972,"nylon-guitar":1.72,"steel-guitar":1.79,"muted-guitar":1.803,"clean-guitar":1.775,"crunch-guitar":0.23,"harp":1.667,"koto-pluck":1.738,"twang-pluck":1.647,"buzz-pluck":0.261,"synth-pluck":0.833,"future-pluck":2.19,"bell-pluck":1.01,"soft-pluck":1.422,"square-pluck":0.967,"chip-pluck":1.84,"lo-fi-pluck":1.74,"stab-pluck":3.275,"dub-pluck":1.775,"water-pluck":1.155,"glass-pluck":1.044,"arp-pluck":1.933,"analog-pluck":1.553,"rubber-pluck":1.134,"mallet-pluck":1.087,"marimba":1.095,"vibraphone":0.921,"glockenspiel":0.883,"kalimba":1.04,"music-box":0.888,"steel-pan":0.885,"tubular-bell":0.682,"crystal-bell":0.81,"celesta":1.02,"xylophone":1.299,"fm-bell":0.824,"church-bell":0.565,"gamelan":0.85,"tiny-bell":0.873,"hand-bell":0.735,"soft-mallet":0.992,"singing-bowl":0.698,"mallet-synth":0.897,"lo-fi-marimba":1.062,"bright-vibes":0.863,"wood-chime":1.251,"strings-ensemble":0.524,"slow-strings":0.566,"staccato-strings":0.884,"pizzicato":1.98,"low-solo-string":1.098,"solo-string":1.13,"brass-section":0.658,"brass-stab":0.789,"soft-horn":1.097,"bright-horn":1.144,"flute":0.683,"pan-flute":0.791,"reed-wind":0.655,"ocarina":0.786,"orchestra-hit":0.916,"tremolo-strings":0.778,"minor-stab":0.906,"major-stab":0.916,"house-organ-chord":1.05,"rave-stab":0.303,"dub-chord":1.031,"maj7-keys-chord":0.657,"minor-7-pad-chord":0.778,"future-chord":1.092,"detroit-chord":1.514,"sus-stab":0.937,"power-chord":0.167,"gospel-chord":1.242,"lo-fi-chord":0.536,"tension-stab":0.884,"vox-ah":1.468,"vox-oo":0.621,"vox-ee":0.388,"vox-oh":0.997,"vox-eh":0.731,"synth-choir":0.762,"dark-choir":0.454,"vox-chop":1.316,"robot-vox":0.185,"airy-vox":1.632,"vox-pluck":1.879,"hum":0.394,"whisper-pad":2.121,"noise-riser":0.786,"long-riser":0.818,"synth-riser":0.726,"quick-riser":0.795,"snare-roll-build":1.063,"noise-downlifter":0.765,"synth-downer":0.563,"sub-drop":0.824,"boom-drop":0.399,"impact":0.504,"dark-impact":0.71,"clang-impact":0.514,"explosion":0.48,"whoosh":0.839,"filter-sweep":1.173,"zap":0.712,"laser":0.904,"blip":0.744,"bubble":0.743,"reverse-crash":0.504,"reverse-swell":0.375,"vinyl-crackle":0.434,"tape-hiss":0.391,"glitch":0.736,"siren":0.332,"party-horn":0.418,"spinback":0.558,"coin":0.328,"power-up":0.326,"alarm":0.191}/*END*/;
for (const id in G) if (SND[id]) SND[id].g = G[id];

/* ---------------- lookup and search ---------------- */
const byCat = {};
Object.entries(SND).forEach(([id, s]) => (byCat[s.cat] = byCat[s.cat] || []).push(id));
Object.values(byCat).forEach(a => a.sort((x, y) => SND[x].ord - SND[y].ord));
B.catIds = c => byCat[c] || [];
B.sndCat = id => SND[id] ? SND[id].cat : '';
B.shortName = id => { const s = SND[id], n = CAT[s.cat] && CAT[s.cat].noun; return n && s.name.endsWith(' ' + n) ? s.name.slice(0, -n.length - 1) : s.name; };

const tok = s => String(s || '').toLowerCase().replace(/hi[\s-]?hat/g, 'hat').replace(/lo[\s-]?fi/g, 'lofi').split(/[^a-z0-9]+/).filter(Boolean)
  .map(w => w.length > 3 && w.endsWith('s') && !w.endsWith('ss') ? w.slice(0, -1) : w);
const CSYN = {kick:'Kicks', bd:'Kicks', '808':'808s', snare:'Snares', sd:'Snares', clap:'Claps', rim:'Rims & Snaps', snap:'Rims & Snaps', stick:'Rims & Snaps',
  hat:'Hats', hh:'Hats', closed:'Hats', open:'Open Hats', cymbal:'Cymbals', crash:'Cymbals', ride:'Cymbals', tom:'Toms', perc:'Percussion', percussion:'Percussion',
  bass:'Bass', sub:'Bass', lead:'Leads', synth:'Leads', pad:'Pads', key:'Keys', piano:'Keys', ep:'Keys', organ:'Keys', rhode:'Keys', wurli:'Keys',
  pluck:'Plucks', guitar:'Plucks', bell:'Mallets & Bells', mallet:'Mallets & Bells', marimba:'Mallets & Bells', vibe:'Mallets & Bells',
  string:'Strings & Brass', violin:'Strings & Brass', cello:'Strings & Brass', brass:'Strings & Brass', horn:'Strings & Brass', trumpet:'Strings & Brass', flute:'Strings & Brass',
  chord:'Chords & Stabs', stab:'Chords & Stabs', vox:'Vox', vocal:'Vox', voice:'Vox', choir:'Vox', fx:'FX', sfx:'FX', riser:'FX', impact:'FX', effect:'FX', transition:'FX', sweep:'FX'};
let IX = null;
const index = () => IX || (IX = Object.fromEntries(Object.entries(SND).map(([id, s]) => [id, {n:new Set(tok(s.name)), t:new Set(tok(s.tags + ' ' + s.desc)), c:new Set(tok(s.cat)), nn:B.norm(s.name), sn:B.norm(B.shortName(id))}])));
const catOf = q => { const n = B.norm(q); return B.CATS.find(c => B.norm(c.name) == n || B.norm(c.name).startsWith(n) && n.length > 2)?.name || CSYN[tok(q)[0]] || null; };
const some = (set, w) => { for (const x of set) if (x.startsWith(w)) return true; return false; };
// best matches first; "Category: name" limits the search to that category
B.searchSounds = (q, limit = 200) => {
  let raw = String(q || '').trim(), hint = null;
  const m = raw.match(/^([^:]{2,30}):\s*(.*)$/);
  if (m) { hint = catOf(m[1]); raw = m[2] || m[1]; }
  const qs = tok(raw), qn = B.norm(raw), I = index(), out = [];
  if (!qs.length && !hint) return [];
  for (const [id, s] of Object.entries(SND)) {
    if (hint && s.cat != hint) continue;
    const x = I[id]; let sc = 0, hits = 0;
    if (id == raw.toLowerCase() || x.nn == qn || hint && x.sn == qn) sc += 100;
    else if (qn.length > 2 && x.nn.startsWith(qn)) sc += 12;
    else if (qn.length > 2 && x.nn.includes(qn)) sc += 6;
    for (const w of qs) {
      let h = x.n.has(w) ? 10 : w.length > 2 && some(x.n, w) ? 6 : 0;
      if (CSYN[w] == s.cat) h = Math.max(h, 8) + 8; else if (x.c.has(w)) h = Math.max(h, 8);
      if (!h) h = x.t.has(w) ? 4 : w.length > 3 && some(x.t, w) ? 2 : 0;
      if (h) { hits++; sc += h; }
    }
    if (hint && !qs.length) sc = 1;
    if (sc > 0) out.push([sc + hits * 5, CAT[s.cat].i, s.ord, id]);
  }
  if (!out.length && hint) return B.searchSounds(raw, limit);
  out.sort((a, b) => b[0] - a[0] || a[1] - b[1] || a[2] - b[2]);
  return out.slice(0, limit).map(r => r[3]);
};
B.findSound = q => { if (q == null) return null; const s = String(q).trim(); if (SND[s]) return s; if (SND[s.toLowerCase()]) return s.toLowerCase(); return B.searchSounds(s, 1)[0] || null; };
// compact list for the assistant's instructions
B.soundCatalog = () => B.CATS.map(c => `${c.name}: ${B.catIds(c.name).map(B.shortName).join(', ')}`).join('\n');
B.soundCount = () => Object.keys(SND).length;
})();
