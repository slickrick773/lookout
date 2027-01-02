import * as F from './map_file.mjs';
import { BUILDINGS_MOST, ask, buildingQuery, cameraQuery, countQuery, findTowns, groundQuery, partsOf } from './ask.mjs';
import { inOrderOfNumber, nothing, readElements } from './map_draw.mjs';
import { MAPS_MOST, among, cardTrouble, lookAt, putFile, takeOff } from './card.mjs';
const $ = id => document.getElementById(id), SQUARES_MOST = 16000;   // Past this the shared server is asked for too much at once.
let town = null, box = null, made = null, worker = null, turn = 0, saving = false, got = null;   // got: what the server has given for one area, so that a second try goes on from there.
const tell = (id, text, how = '') => { $(id).textContent = text; $(id).className = 'said ' + how; };
const bar = (id, value) => { $(id).hidden = value === null; if (value !== null) $(id).value = value; };
const size = n => n >= 1e6 ? `${(n / 1e6).toFixed(0)} MB` : `${Math.max(1, Math.round(n / 1000))} KB`;
if (!window.OffscreenCanvas || !window.CompressionStream || !window.isSecureContext) {
  $('cannot').hidden = false; $('cannot').textContent = 'This browser cannot make a map. Use a new Chrome or Edge on a computer.'; $('findit').disabled = true;
}

// ---- 1. The town.
function forget() {
  turn++; worker?.terminate(); worker = null; made = null;
  $('make').disabled = !box; $('stop').hidden = true; bar('bar', null); $('look').hidden = true;
  $('save').disabled = $('keep').disabled = true; $('sure').hidden = true; bar('savebar', null);
  $('two').classList.toggle('wait', !box); $('three').classList.add('wait');
  tell('makesaid', box ? 'Ready.' : 'Pick your town first.'); tell('savesaid', 'Make your map first.');
}
function choices(where, name, items, picked) {
  $(where).replaceChildren(...items.map((item, i) => {
    const label = document.createElement('label'), radio = document.createElement('input');
    Object.assign(radio, { type: 'radio', name, disabled: !!item.off });
    radio.addEventListener('change', () => picked(items[i]));
    label.append(radio, item.line);
    return label;
  }));
  $(where).hidden = false;
}
$('find').addEventListener('submit', async event => {
  event.preventDefault();
  const text = $('town').value.trim();
  if (saving) return;
  if (!text) return tell('townsaid', 'Type your town first.', 'bad');
  town = box = got = null; forget(); $('towns').replaceChildren(); $('reach').hidden = true;
  $('findit').disabled = true; tell('townsaid', 'Looking…');
  try {
    const found = await findTowns(text);
    if (!found.length) return tell('townsaid', 'No town of that name. Check the spelling, and add the state.', 'bad');
    choices('towns', 'town', found, pickTown);
    tell('townsaid', found.length === 1 ? 'Is this it? Pick it.' : 'Which one? Pick it.');
    if (found.length === 1) { $('towns').querySelector('input').checked = true; pickTown(found[0]); }
  } catch (error) { tell('townsaid', error.message, 'bad'); } finally { $('findit').disabled = false; }
});
function pickTown(t) {
  if (saving) return;
  town = t; box = null; forget();
  const wide = [['The town and about 10 miles round it', 10], ['The town itself', .5]].map(([line, miles]) => [line, F.widened(t.box, miles)]);
  // A big city: its middle alone, where the search puts its name.
  if (F.countSquares(wide[0][1]) > SQUARES_MOST) wide.push(['The middle of it, about 5 miles each way', F.widened([...t.mid, ...t.mid], 5)]);
  const sizes = wide.map(([line, b]) => {
    const [east, north] = F.across(b), many = F.countSquares(b);
    return { box: b, off: many > SQUARES_MOST, line: `${line}: ${east} by ${north} miles${many > SQUARES_MOST ? ' (too big for this page)' : `, up to ${size(many * 5000)}`}` };
  });
  choices('reach', 'reach', sizes, r => { if (saving) return; box = r.box; forget(); });
  const ask = document.createElement('p'); ask.className = 'said'; ask.textContent = 'How much of it?'; $('reach').prepend(ask);
  const first = sizes.findIndex(w => !w.off);
  if (first < 0) return tell('townsaid', 'That place is too big for this page. Pick a smaller town or a part of the city.', 'bad');
  $('reach').querySelectorAll('input')[first].checked = true; box = sizes[first].box; forget();
  tell('townsaid', 'Then press Make my map.');
}

// ---- Places of your own: read as they are typed, and put in a map already made without drawing it again.
let own = [], ownWrong = false;
function readOwn() {
  try {
    own = F.ownPlaces($('places').value); ownWrong = false;
    if (!own.length && $('places').value.trim()) throw Error('There is no place in that yet. Paste the two numbers, with a comma between them.');
    tell('ownsaid', own.length ? `${own.length} ${own.length === 1 ? 'place' : 'places'}.` : '', 'good');
  } catch (error) { own = []; ownWrong = true; tell('ownsaid', error.message, 'bad'); }
  $('sure').hidden = true;
  if (made) finished();
}
$('places').addEventListener('input', readOwn);
$('openlist').addEventListener('click', () => $('listfile').click());
$('listfile').addEventListener('change', async () => {
  const file = $('listfile').files[0];
  $('listfile').value = '';
  if (!file) return;
  if (file.size > 1e6) return tell('ownsaid', 'That file is too big to be a list of places.', 'bad');
  $('places').value = await file.text(); readOwn();
});
$('keeplist').addEventListener('click', () => {
  if (!$('places').value.trim()) return tell('ownsaid', 'There is no place to save yet.', 'bad');
  download('my-list.txt', new Blob([$('places').value], { type: 'text/plain' }));
});
function download(name, blob) { const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = name; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 60000); }
// The camera file for the map that is made, and what there is to save.
function finished() {
  const cameras = F.camerasFile(made.areaName, made.cams.date, made.cams.elements.filter(e => e.type === 'node'), own);
  made.cameras = cameras;
  made.files = [made.files[0], ...(cameras.readers + cameras.police + cameras.city + cameras.own ? [['cameras.cam', new Blob([cameras.file])]] : [])];
  const mine = own.length ? ` And ${cameras.own} of your own${cameras.left ? `; ${cameras.left} left out, at a camera already mapped or at another of yours` : ''}.` : '';
  tell('makesaid', `Done: ${made.name}, ${size(made.files[0][1].size)}. For ${made.where}: ${cameras.readers} plate readers, ${cameras.police} police and ${cameras.city} city cameras.${mine}`, 'good');
  $('save').disabled = saving || ownWrong || !window.showDirectoryPicker; $('keep').disabled = saving || ownWrong;
  if (ownWrong) tell('savesaid', 'Mend your list of places first, or empty it.', 'bad');
  else tell('savesaid', window.showDirectoryPicker ? 'Ready.' : 'This browser cannot write to a card. Download the files, and put them in a folder named maps on the card.');
}

// ---- 2. Making it.
$('stop').addEventListener('click', () => { forget(); tell('makesaid', 'Stopped. Nothing was saved.'); });
$('make').addEventListener('click', async () => {
  forget();
  const mine = turn, still = () => mine === turn, name = F.plainName(town.name, F.NAME_MOST) || 'MY MAP', here = town, area = box;
  const step = async (line, query) => { tell('makesaid', line); const answer = await ask(query, text => still() && tell('makesaid', text)); if (!still()) throw null; return answer; };
  $('make').disabled = true; $('stop').hidden = false; $('bar').removeAttribute('value'); $('bar').hidden = false;
  try {
    const began = performance.now();
    if (got?.key !== area.join()) got = { key: area.join(), dates: [], next: 0 };
    const g = got;
    g.cams ??= await step('1 of 4: getting the cameras…', cameraQuery(here.state, area));
    if (!g.drawn) {
      const ground = await step('2 of 4: getting roads, water and parks…', groundQuery(area));
      if (!ground.elements.length) throw Error('There is nothing mapped there. Pick another town.');
      g.dates.push(ground.date); g.drawn = readElements(ground.elements, nothing());
    }
    g.many ??= Number((await step('3 of 4: getting buildings…', countQuery(area))).elements[0]?.tags?.ways ?? 0);
    if (g.many > BUILDINGS_MOST) throw Error(`There are ${g.many.toLocaleString('en')} buildings there, too many for this page. Pick the town itself, or a smaller one.`);
    for (const parts = partsOf(area, g.many); g.next < parts.length; g.next++) {
      const homes = await step(`3 of 4: getting buildings${parts.length > 1 ? `, part ${g.next + 1} of ${parts.length}` : ''}…`, buildingQuery(parts[g.next]));
      readElements(homes.elements, g.drawn); g.dates.push(homes.date);
    }
    const fetched = performance.now(), date = [...g.dates].sort()[0];
    const areaName = F.plainName(here.state && here.stateName || name, F.AREA_MOST);
    const map = await new Promise((done, fail) => {
      worker = new Worker('worker.mjs', { type: 'module' });
      worker.onerror = () => fail(Error('Drawing stopped. Close other tabs and try again.'));
      worker.onmessage = ({ data }) => {
        if (data.error) fail(Error(data.error)); else if (data.map) done(data);
        else { bar('bar', data.done / data.of); tell('makesaid', `4 of 4: drawing, ${Math.floor(100 * data.done / data.of)} %`); }
      };
      worker.postMessage({ name, box: area, date, drawn: inOrderOfNumber(g.drawn) });
    });
    worker.terminate(); worker = null;
    await show(map.map, area);
    if (!still()) return;
    made = { files: [[F.fileNameFor(name), map.map]], box: area, areaName, name, where: here.stateName || 'this area', cams: g.cams,
      facts: { squares: map.squares, ways: map.ways, areas: map.areas, fetchMs: fetched - began, drawMs: performance.now() - fetched } };
    $('three').classList.remove('wait'); finished();
    bar('bar', null); $('stop').hidden = true; $('make').disabled = false;
  } catch (error) {
    if (!still() || error === null) return;
    forget(); tell('makesaid', error.message, 'bad');
  }
});
// A look at it, read back out of the finished file: the area alone, at the closest zoom that is not wider than the page shows well.
async function show(blob, area) {
  const edge = zoom => { const [x0, y0] = F.shares(area[2], area[1]), [x1, y1] = F.shares(area[0], area[3]), whole = F.SIDE * 2 ** zoom; return [x0, y0, x1, y1].map(v => Math.round(v * whole)); };
  const zoom = [13, 12, 11].find(z => edge(z)[2] - edge(z)[0] <= 1400) ?? 11, order = F.inOrder(area), [x0, y0, x1, y1] = edge(zoom), look = $('look');
  const list = new DataView(await blob.slice(1024, 1024 + 8 * order.length).arrayBuffer());
  look.width = x1 - x0; look.height = y1 - y0;
  const ctx = look.getContext('2d');
  for (let i = 0; i < order.length; i++) {
    const [z, c, r] = order[i];
    if (z !== zoom) continue;
    const at = list.getUint32(8 * i, true) * F.BLOCK, raw = await F.inflated(await blob.slice(at, at + list.getUint32(8 * i + 4, true)).arrayBuffer()), picture = ctx.createImageData(F.SIDE, F.SIDE);
    for (let p = 0, o = 0; p < raw.length; p += 2, o += 4) {
      const v = raw[p] | raw[p + 1] << 8;
      picture.data.set([(v >> 8 & 0xF8) * 1.3, (v >> 3 & 0xFC) * 1.3, (v << 3 & 0xF8) * 1.3, 255], o);
    }
    ctx.putImageData(picture, c * F.SIDE - x0, r * F.SIDE - y0);
  }
  look.hidden = false;
}

// ---- 3. The card.
$('keep').addEventListener('click', () => {
  for (const [name, blob] of made.files) download(name, blob);
  tell('savesaid', 'Downloaded. Put the files in a folder named maps on the card.', 'good');
});
$('save').addEventListener('click', async () => {
  let root, card;
  $('sure').hidden = true;
  try { root = await window.showDirectoryPicker({ mode: 'readwrite', id: 'lookout-card' }); } catch (error) { return error.name === 'AbortError' ? tell('savesaid', 'No card was picked.') : tell('savesaid', cardTrouble(error), 'bad'); }
  try { card = await lookAt(root); } catch (error) { return tell('savesaid', cardTrouble(error), 'bad'); }
  const [file, map] = made.files[0], cams = made.files[1], on = among(card.held, file, made.box), many = list => list.map(h => h.name).join(', ');
  const room = MAPS_MOST + on.inside.length + (on.again ? 1 : 0);
  if (card.held.length >= room) return tell('savesaid', `The card has ${card.held.length} maps, and a handheld reads ${MAPS_MOST}. Take one out of its maps folder first.`, 'bad');
  const other = cams && card.cameras && card.cameras.area !== made.areaName, lines = [], picks = [];
  let added = null, addedWrong = '';                          // Your places with the cameras the card has, when those are not this map's.
  if (other && own.length) {
    try { added = F.withPlaces(await card.cameras.whole(), own); } catch (error) { addedWrong = error.message; }
    lines.push(added ? `The card keeps its cameras for ${card.cameras.area}. ${added.own} of your places ${added.own === 1 ? 'is' : 'are'} added to them.` : addedWrong);
  }
  // The places the card has and the new file would not: kept, unless it is said otherwise.
  let kept = null;
  if (cams && card.cameras?.own) {
    try { const both = F.withPlaces(new Uint8Array(await cams[1].arrayBuffer()), F.placesIn(await card.cameras.whole())); if (both.own) kept = both; } catch { if (!other) lines.push("The card's own camera file is not whole, so the places in it cannot be kept. Saving replaces it."); }
  }
  if (!card.known) lines.push(`Lookout has not used ${card.name ? `"${card.name}"` : 'this card'} before. Is it the handheld's card?`);
  if (on.again) lines.push(`The card already has ${on.name}. Saving replaces it with this one.`);
  if (on.round.length) lines.push(`The card already has a map of all this and more: ${on.round.map(h => `${h.name}, from ${h.date}`).join('; ')}. The handheld may go on showing that one.`);
  if (on.inside.length) picks.push({ key: 'off', on: true, line: `Take off ${many(on.inside)}. The new map covers all of it, and the handheld may show the old one if it stays.` });
  if (other) picks.push({ key: 'cams', on: false, line: `Replace the cameras. The card has those for ${card.cameras.area}${card.cameras.own ? `, with ${card.cameras.own} places of your own list` : ''}; yours here are for ${made.areaName}.${own.length ? ' Your places go in either way.' : ''} A card holds one file of them.` });
  if (kept) picks.push({ key: 'keep', on: true, line: `${other ? 'If you replace them, keep' : 'Keep'} the ${kept.own === 1 ? 'place' : `${kept.own} places`} already on the card that ${kept.own === 1 ? 'is' : 'are'} not in your list here.` });
  const go = () => { $('sure').hidden = true; const said = Object.fromEntries(picks.map(p => [p.key, p.box.checked]));
    put(root, [[on.name, map], ...(cams && (!other || said.cams) ? [said.keep ? ['cameras.cam', new Blob([kept.file])] : cams] : added?.own ? [['cameras.cam', new Blob([added.file])]] : [])], said.off ? on.inside : [], on.meets); };
  if (!lines.length && !picks.length) return put(root, [[on.name, map], ...(cams ? [cams] : [])], [], on.meets);
  const words = lines.map(line => Object.assign(document.createElement('p'), { textContent: line }));
  const boxes = picks.map(pick => { const label = document.createElement('label'); pick.box = Object.assign(document.createElement('input'), { type: 'checkbox', checked: pick.on }); label.append(pick.box, pick.line); return label; });
  const button = (text, quiet, then) => Object.assign(document.createElement('button'), { textContent: text, className: quiet ? 'quiet' : '', onclick: then });
  $('sure').replaceChildren(...words, ...boxes, button('Save', false, go), button('Cancel', true, () => { $('sure').hidden = true; tell('savesaid', 'Nothing was saved.'); }));
  $('sure').hidden = false; tell('savesaid', 'Look at this first, then press Save.');
});
async function put(root, files, off, meets) {
  saving = true; $('save').disabled = $('make').disabled = $('findit').disabled = $('places').disabled = $('openlist').disabled = true;
  try {
    for (const [name, blob] of files) await putFile(root, name, blob, (doing, part) => { bar('savebar', part); tell('savesaid', `${doing} ${name}, ${Math.floor(100 * part)} %. Leave the card in.`); });
    for (const old of off) await takeOff(root, old.file);         // Only once the new one has read back whole.
    tell('savesaid', `Saved and checked. Eject the card, put it in the handheld and turn it on. DRIVE shows the map once you are in that area.${meets.length ? ` Part of it is on ${meets.map(h => h.name).join(', ')} too: there the handheld shows one of them.` : ''} For a second handheld, put its card in and press Save to card again.`, 'good');
  } catch (error) { tell('savesaid', cardTrouble(error), 'bad'); } finally { saving = false; bar('savebar', null); $('save').disabled = $('make').disabled = $('findit').disabled = $('places').disabled = $('openlist').disabled = false; }
}
window.lookoutMade = () => made;                                 // For the desk's own check of the files.
