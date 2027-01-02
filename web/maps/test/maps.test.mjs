// The page's files held against the computer tools' own reading of them, at made-up places near 0.5, 0.5.
import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { webcrypto } from 'node:crypto';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import * as F from '../map_file.mjs';
import { Busy, ask, buildingQuery, cameraQuery, findTowns, groundQuery, partsOf } from '../ask.mjs';
import { K, LETTERS, ROADS, kindOf, namesAt, readElements, ringsOf, short } from '../map_draw.mjs';
import { among, lookAt, putFile, takeOff } from '../card.mjs';
const python = (code, ...args) => execFileSync('python3', ['-c', 'import sys,json; sys.path.insert(0, "tools")\n' + code, ...args], { encoding: 'utf8', maxBuffer: 1 << 26 });
globalThis.crypto ??= webcrypto;   // Node 18 has it, and not as a global.
// Some of the computer tools need numpy. Without it what is held against them is not tried.
const skip = (() => { try { python('import numpy'); return false; } catch { return 'no numpy here'; } })();
const box = F.widened([.5, .5, .51, .51], .5);

test('a map made here is whole by tools/map_pack.py, square for square', async () => {
  const folder = mkdtempSync(join(tmpdir(), 'maps-'));
  try {
    const map = new F.MapFile({ name: F.plainName('Made-up Tøwn', 24), box, date: '2026-12-31' }), order = F.inOrder(box);
    assert.throws(() => map.blob(), /not whole/);
    for (let i = 0; i < order.length; i++) await map.add(new Uint8Array(F.SQUARE_BYTES).fill(i % 5));
    await assert.rejects(map.add(new Uint8Array(F.SQUARE_BYTES)), /does not belong/);
    const path = join(folder, F.fileNameFor(map.name));
    writeFileSync(path, new Uint8Array(await map.blob().arrayBuffer()));
    const said = JSON.parse(python(`import map_pack as m, struct, zlib
pack, squares, wrong = m.check_file(sys.argv[1]); d = open(sys.argv[1], "rb").read(); order = list(m.in_order(pack))
at = [struct.unpack_from("<II", d, 1024 + 8 * i) for i in range(len(order))]
print(json.dumps([wrong, order, [zlib.decompress(d[b * 512:b * 512 + n])[0] for b, n in at], pack["name"], len(set(at))]))`, path));
    assert.deepEqual(said, [[], order, order.map((_, i) => i % 5), 'MADE-UP TOWN', 5]);
    assert.equal(path.endsWith('made-up-town.map'), true);
  } finally { rmSync(folder, { recursive: true }); }
});

const tagged = [
  { 'surveillance:type': 'ALPR', direction: '90;N;NNW' }, { 'surveillance:type': 'camera;alpr', 'camera:direction': '350-10' }, { 'surveillance:type': 'ALPR', direction: '0-360' },
  { 'surveillance:type': 'ALPR', direction: 'S-W, 720, -45,x' }, { 'surveillance:type': 'ALPR', direction: '10-200' }, { 'surveillance:type': 'ALPR', direction: '1;1;3;5;7;9;11;13' },
  { operator: 'Made-up Police Department' }, { operator: 'City of Made-up' }, { operator: 'City of Éxample', 'surveillance:type': 'camera' }, { operator: 'City of Made-up', surveillance: 'traffic' },
  { operator: 'City of Made-up Department of Transportation' }, { operator: 'City of Made-up', 'operator:type': 'private' }, { operator: 'Made-up County', 'operator:type': 'government' },
  { operator: 'Made-up City College', 'operator:type': 'government' }, { operator: 'Made-up County' }, { 'surveillance:type': 'guard', operator: 'police' }, {}, { operator: 'Homeowners of the Village of X' },
].map((t, i) => ({ type: 'node', id: i + 1, lat: .5 + i * .003, lon: .5 + (i * 7 % 5) * .01, tags: { man_made: 'surveillance', ...t } }));
test('the cameras taken, their bearings and the file are tools/make_cameras.py\'s, byte for byte', { skip }, () => {
  const made = F.camerasFile('MADE-UP', '2026-12-31', tagged);
  const theirs = Buffer.from(python(`import make_cameras as m, base64
c = [(n["lat"], n["lon"], m.bearings(n["tags"]), m.kind_of(n["tags"])) for n in json.loads(sys.argv[1])]
d = m.file_of("MADE-UP", "2026-12-31", [x[:3] + (m.POLICE if x[3] == m.CITY else x[3],) for x in c if x[3]]); m.check(d); print(base64.b64encode(d).decode())`, JSON.stringify(tagged)), 'base64');
  assert.deepEqual(Buffer.from(made.file), theirs);
  assert.deepEqual([made.readers, made.police, made.city], [6, 1, 3]);
  assert.deepEqual(F.camerasHead(made.file), { area: 'MADE-UP', own: 0 });
  const plain = F.camerasFile('MADE-UP', '2026-12-31', tagged.slice(0, 6));
  assert.equal(new TextDecoder().decode(plain.file.subarray(0, 512)).includes('police='), false);
});

test('places of your own are read, and filed, as tools/make_cameras.py does it', { skip }, () => {
  const text = 'latitude,longitude,note\r\n0.5001, 0.5, beside the first camera\n0.701,0.702,"First, and Main"\n\n(0.70101, 0.70201)\n-0.25,-0.5\n', places = F.ownPlaces(text);
  assert.deepEqual(places, [{ lat: .5001, lon: .5 }, { lat: .701, lon: .702 }, { lat: .70101, lon: .70201 }, { lat: -.25, lon: -.5 }]);
  const made = F.camerasFile('MADE-UP', '2026-12-31', tagged, places);
  const theirs = Buffer.from(python(`import make_cameras as m, base64
n, p = json.loads(sys.argv[1]); c = [(x["lat"], x["lon"], m.bearings(x["tags"]), m.kind_of(x["tags"])) for x in n]
c = [x[:3] + (m.POLICE if x[3] == m.CITY else x[3],) for x in c if x[3]]
d = m.file_of("MADE-UP", "2026-12-31", c + m.unconfirmed([(x["lat"], x["lon"]) for x in p], c)); m.check(d); print(base64.b64encode(d).decode())`, JSON.stringify([tagged, places])), 'base64');
  assert.deepEqual(Buffer.from(made.file), theirs);
  assert.deepEqual([made.own, made.left, F.camerasHead(made.file).own], [2, 2, 2]);
  // With no mapped camera at all the file holds only these, and is still whole.
  const alone = F.camerasFile('MADE-UP', '2026-12-31', [], places.slice(1));
  assert.equal(python('import make_cameras as m, base64; h = m.check(base64.b64decode(sys.argv[1])); print(h["cameras"], h["police"], h["unconfirmed"])', Buffer.from(alone.file).toString('base64')).trim(), '0 0 2');
});

test('places of your own go in with the cameras a card has already, and nothing of those is changed', () => {
  const one = { lat: .701, lon: .702 }, two = { lat: -.25, lon: -.5 };
  const card = F.camerasFile('TWO, STATES', '2026-12-31', tagged, [one]).file, whole = F.camerasFile('TWO, STATES', '2026-12-31', tagged, [one, two]).file;
  const put = F.withPlaces(card, [{ lat: .70101, lon: .70201 }, two]);
  assert.deepEqual(put.file, whole); assert.deepEqual([put.own, put.left], [1, 1]);
  const readers = tagged.slice(0, 6);
  assert.deepEqual(F.withPlaces(F.camerasFile('X', '2026-12-31', readers).file, [two]).file, F.camerasFile('X', '2026-12-31', readers, [two]).file);
  assert.deepEqual(F.withPlaces(card, []).file, card);
  for (const bad of [card.subarray(0, card.length - 1), card.subarray(0, 600), new Uint8Array(700)]) assert.throws(() => F.withPlaces(bad, [two]), /not whole/);
});

test('the places a card has are kept when a new list for the same state goes on it', () => {
  const old = [{ lat: .701, lon: .702 }, { lat: -.25, lon: -.5 }, { lat: .71, lon: .72 }], fresh = { lat: .6, lon: .61 };
  const card = F.camerasFile('ONE STATE', '2026-12-31', tagged, old).file, made = F.camerasFile('ONE STATE', '2027-01-01', tagged, [fresh, old[0]]).file;
  const held = F.placesIn(card), both = F.withPlaces(made, held);
  assert.equal(held.length, 3); assert.equal(both.own, 2);                     // The one in both lists is not put in twice.
  assert.equal(F.placesIn(both.file).length, 4);
  for (const p of [...old, fresh]) assert.ok(F.placesIn(both.file).some(q => Math.abs(p.lat - q.lat) < 1e-5 && Math.abs(p.lon - q.lon) < 1e-5));
  assert.deepEqual(both.file, F.camerasFile('ONE STATE', '2027-01-01', tagged, [...old, fresh]).file);
  assert.equal(F.withPlaces(both.file, held).own, 0);                          // Saved once more: nothing is missing, and nothing is asked.
  assert.deepEqual(F.placesIn(F.camerasFile('X', '2026-12-31', tagged).file), []);
});

test('a list of places that is wrong is told by its line, and never what is on it', () => {
  assert.deepEqual(F.ownPlaces(' \n'), []);
  for (const [text, said] of [['0.5,0.5\nsecret street', /Line 2 /], ['5 Main Street', /Line 1 /], ['0.5;0.5', /Line 1 /], ['95,0.5', /Line 1 .*Latitude comes first/], ['0.5,181', /not on the map/], ['0.5,', /Line 1 /], ['1e1,0.5', /Line 1 /]])
    assert.throws(() => F.ownPlaces(text), error => said.test(error.message) && !/secret|Main/.test(error.message));
  assert.throws(() => F.ownPlaces('0.5,0.5\n'.repeat(F.SPOTS_MOST + 1)), /more than 5,000/);
});

test('what is drawn, and shores joined into rings', () => {
  assert.deepEqual(kindOf({ highway: 'primary' }), [K.ROAD, 'primary']);
  assert.equal(kindOf({ highway: 'constructor' }), null);
  assert.equal(kindOf({ highway: 'footway' }), null);
  assert.deepEqual(kindOf({ building: 'yes' }), [K.BUILDING, '']);
  const p = (lat, lon) => ({ lat, lon }), a = [p(.5, .5), p(.5, .6), p(.6, .6)], b = [p(.5, .5), p(.6, .5), p(.6, .6)];
  assert.deepEqual(ringsOf([a, b]).map(r => r.length), [1, 0]);
  assert.deepEqual(ringsOf([a]).map(r => r.length), [0, 1]);
  const got = readElements([{ type: 'relation', id: 2, tags: { type: 'multipolygon', natural: 'water' }, members: [a, b].map(geometry => ({ type: 'way', geometry })) }, { type: 'way', id: 1, tags: { highway: 'service' }, geometry: a }, { type: 'way', id: 1, tags: { highway: 'service' }, geometry: a }]);
  assert.deepEqual([got.ways.length, got.areas.length], [1, 1]);
});

test('the roads\' look and their names are tools/render_squares.py\'s, each name in the same place', t => {
  // A made-up town: streets across and down at a slant, each in several ways and some drawn backwards, a winding road, and one that leaves the map.
  const kinds = ['primary', 'secondary', 'tertiary', 'residential', 'motorway'], town = [];
  const way = (tags, places) => town.push({ type: 'way', id: town.length + 1, tags, geometry: places.map(([lat, lon]) => ({ lat: Number(lat.toFixed(7)), lon: Number(lon.toFixed(7)) })) });
  for (let i = 0; i < 24; i++) for (let part = 0; part < 4; part++) {
    const down = i % 2, at = n => { const a = .502 + i * .0011, b = .5 + n * .004; return down ? [b, a + n * .0004] : [a - n * .0003, b]; }, places = [0, .3, .7, 1].map(f => at(part + f));
    way({ highway: kinds[i % 5], name: `${down ? 'North' : 'East'} Made-up Nº ${i} ${i % 3 ? 'Street' : 'Avenue'}`, ...(i % 5 === 4 ? { ref: `X ${i};Y 9` } : {}) }, part % 2 ? places.reverse() : places);
  }
  way({ highway: 'residential', name: 'Winding Lane' }, Array.from({ length: 60 }, (_, i) => [.52 + Math.sin(i / 3) * .0012, .5 + i * .0005]));
  way({ highway: 'tertiary', name: 'Far Road' }, Array.from({ length: 40 }, (_, i) => [.505, .51 + i * .002]));
  way({ highway: 'service', name: 'Alley' }, [[.5, .5], [.51, .51]]);
  const ways = readElements(town).ways, area = [.5, .5, .53, .53];
  let said;
  try {
    said = JSON.parse(python(`import numpy as np, render_squares as r
town, area = json.loads(sys.argv[1])
roads = [(w["tags"]["highway"], w["tags"].get("name", ""), w["tags"].get("ref", ""), np.array([p["lat"] for p in w["geometry"]]), np.array([p["lon"] for p in w["geometry"]])) for w in town]
print(json.dumps([[{"%d,%d" % k: v for k, v in r.names_at(roads, area, z).items()} for z in range(11, 17)], r.LETTERS, {k: [v[0], "#%02X%02X%02X" % v[1], v[2]] for k, v in r.ROADS.items()}, r.short("South Éxample  Parkway"), r.STYLE]))`, JSON.stringify([town, area])));
  } catch (error) { if (/No module named 'numpy'/.test(error.stderr)) return t.skip('no numpy here'); throw error; }
  let many = 0;
  for (let zoom = 11; zoom <= 16; zoom++) {
    const mine = Object.fromEntries(namesAt(ways, area, zoom)), theirs = said[0][zoom - 11];
    assert.deepEqual(Object.keys(mine).sort(), Object.keys(theirs).sort());
    for (const k of Object.keys(mine)) {
      assert.deepEqual(mine[k].map(n => n[0]), theirs[k].map(n => n[0]));
      mine[k].forEach((n, i) => { many++; for (let v = 1; v < 6; v++) assert.ok(Math.abs(n[v] - theirs[k][i][v]) < .01, `${zoom} ${k} ${n}`); });
    }
  }
  assert.ok(many > 60, String(many));
  assert.deepEqual([LETTERS, ROADS, short('South Éxample  Parkway'), F.STYLE], said.slice(1));
});

test('a busy server is tried again and said, and half an answer is not taken', async () => {
  const good = { elements: [], osm3s: { timestamp_osm_base: '2026-12-31T01:02:03Z' } }, answers = [{ ok: false, status: 429 }, { ok: true, json: async () => ({ ...good, remark: 'runtime error' }) }, { ok: true, json: async () => good }];
  const said = [];
  assert.deepEqual(await ask('q', t => said.push(t), [2, 1], async () => answers.shift(), async () => {}), { elements: [], date: '2026-12-31' });
  assert.deepEqual(said, ['The map server is busy. Trying again in 2 seconds…', 'The map server is busy. Trying again in 1 seconds…', 'The map server stopped part way. Trying again in 1 seconds…']);
  await assert.rejects(ask('q', () => {}, [1], async () => { throw new TypeError('offline'); }, async () => {}), Busy);
  await assert.rejects(ask('q', () => {}, [1], async () => ({ ok: false, status: 400 }), async () => {}), /said no \(400\)/);
  assert.match(groundQuery(box), /relation\[type=multipolygon\]\[natural/); assert.match(buildingQuery(box), /way\[building\]/);
  assert.match(cameraQuery('XX-YY', box), /area\["ISO3166-2"="XX-YY"\].*\(0\./); assert.match(cameraQuery('', box), /bbox/);
  const towns = await findTowns('x', async () => ({ ok: true, json: async () => [1, 2].map(() => ({ name: 'Made-up', lat: '0.55', lon: '0.56', boundingbox: ['0.5', '0.6', '0.5', '0.6'], address: { state: 'Example' } })) }));
  assert.equal(towns.length, 1); assert.deepEqual([towns[0].box, towns[0].mid], [[.5, .5, .6, .6], [.55, .56]]);
  assert.deepEqual(partsOf([.5, .5, .6, .7], 10), [[.5, .5, .6, .7]]);
  assert.deepEqual(partsOf([.5, .5, .6, .7], 61000), [[.5, .5, .55, .6], [.5, .6, .55, .7], [.55, .5, .6, .6], [.55, .6, .6, .7]]);
});

// A folder as the browser hands one over, in memory.
const none = () => Object.assign(Error('none'), { name: 'NotFoundError' });
function folder(name, held = {}) {
  return { kind: 'directory', name, held, async *entries() { yield* Object.entries(held); },
    async getDirectoryHandle(n, o) { if (!held[n] && o?.create) held[n] = folder(n); if (held[n]?.kind !== 'directory') throw none(); return held[n]; },
    async removeEntry(n) { if (!held[n]) throw none(); delete held[n]; },
    async getFileHandle(n, o) { if (!held[n] && o?.create) held[n] = file(new Uint8Array(0)); if (!held[n]) throw none(); return held[n]; } };
}
function file(bytes, spoil = false) {
  const f = { kind: 'file', blob: new Blob([bytes]), async getFile() { return f.blob; },
    async createWritable() { const parts = []; return { async write(b) { parts.push(b); }, async abort() {}, async close() { const all = new Uint8Array(await new Blob(parts).arrayBuffer()); if (spoil) all[all.length - 1] ^= 1; f.blob = new Blob([all]); } }; } };
  return f;
}
test('the card: told from the computer, its cameras read, a file put and read back', async () => {
  await assert.rejects(lookAt(folder('me', { Documents: folder('d'), Desktop: folder('d') })), /not the card/);
  const cams = F.camerasFile('MADE-UP', '2026-12-31', tagged).file, card = folder('CARD', { maps: folder('maps', { 'one.map': file('x'), '._one.map': file('x'), 'cameras.cam': file(cams) }) });
  assert.deepEqual(await lookAt(card), { name: 'CARD', known: true, held: [{ file: 'one.map' }], cameras: { area: 'MADE-UP', own: 0 } });
  const blank = folder('NEW');
  assert.equal((await lookAt(blank)).known, false);
  const bytes = new Uint8Array(3 << 20).map((_, i) => i * 7);
  await putFile(blank, 'made-up.map', new Blob([bytes]));
  assert.deepEqual(new Uint8Array(await blank.held.maps.held['made-up.map'].blob.arrayBuffer()), bytes);
  blank.held.maps.held['bad.map'] = file('', true);
  await assert.rejects(putFile(blank, 'bad.map', new Blob([bytes])), /did not read back the same/);
});

test('a card with maps on it: what the new one covers, meets, or is covered by, and another town of its name', async () => {
  const head = (name, b, zooms = F.ZOOMS) => { const m = new F.MapFile({ name, box: b, date: '2026-12-31', zooms }); return file(new TextEncoder().encode(m.manifest().padEnd(1024, '\n'))); };
  const on = { 'small.map': head('SMALL', [.52, .52, .55, .55]), 'state.map': head('STATE', [.1, .1, .9, .9], [6, 7, 8, 9, 10, 11]), 'next.map': head('NEXT', [.55, .55, .8, .8]),
    'far.map': head('FAR', [.1, .1, .2, .2]), 'made-up.map': head('MADE-UP', [.1, .1, .2, .2]), 'big.map': head('BIG', [.4, .4, .7, .7]), 'broken.map': file('x') };
  const card = folder('\\', { maps: folder('maps', on) }), seen = await lookAt(card), box = [.5, .5, .6, .6], names = list => list.map(h => h.name);
  assert.deepEqual([seen.name, seen.known, seen.held.length], ['', true, 7]);
  const a = among(seen.held, 'made-up.map', box);
  assert.deepEqual([a.name, a.again, names(a.inside), names(a.round), names(a.meets)], ['made-up-2.map', null, ['SMALL'], ['BIG'], ['STATE', 'NEXT']]);
  const again = among(seen.held, 'small.map', box);
  assert.deepEqual([again.name, again.again.name, again.inside], ['small.map', 'SMALL', []]);
  assert.equal(among(seen.held, 'broken.map', box).again.file, 'broken.map');
  // The maps folder picked in place of the card: the same maps, and a file put in it, not in a maps folder inside it.
  const itself = card.held.maps, within = await lookAt(itself);
  assert.deepEqual([within.known, within.held.length], [true, 7]);
  await putFile(itself, a.name, new Blob(['new'])); await takeOff(itself, 'small.map');
  assert.deepEqual([Object.hasOwn(on, 'made-up-2.map'), Object.hasOwn(on, 'small.map'), Object.hasOwn(on, 'maps')], [true, false, false]);
});
