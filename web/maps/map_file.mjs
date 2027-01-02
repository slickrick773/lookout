// The two files a card's maps folder takes, made in a browser: a map (tools/map_pack.py has its form) and the cameras
// (tools/make_cameras.py has theirs). Nothing here draws, fetches or writes.
export const SIDE = 256, SQUARE_BYTES = SIDE * SIDE * 2, DEEPEST = 18, BLOCK = 512, ZOOMS = [11, 12, 13, 14, 15, 16];
export const CREDIT = '(C) OPENSTREETMAP CONTRIBUTORS', STYLE = 'LOOKOUT DARK 2', NAME_MOST = 24, AREA_MOST = 39;
const MANIFEST_MOST = 1024, FURTHEST = 85.05112878, MILE = 1 / 69.05;

// ---- Where things go. A place as its shares of the whole map, 0 to 1, east and south.
export function shares(lat, lon) {
  const r = Math.max(-FURTHEST, Math.min(FURTHEST, lat)) * Math.PI / 180;
  return [(lon + 180) / 360, (1 - Math.asinh(Math.tan(r)) / Math.PI) / 2];
}
// [first column, first row, last column, last row] of the squares a box [south, west, north, east] touches.
export function squaresOf(box, zoom) {
  const [x0, y0] = shares(box[2], box[1]), [x1, y1] = shares(box[0], box[3]), size = 2 ** DEEPEST;
  return [x0, y0, x1, y1].map(v => Math.max(0, Math.min(size - 1, Math.floor(v * size))) >> (DEEPEST - zoom));
}
export function inOrder(box, zooms = ZOOMS) {
  const all = [];
  for (const zoom of zooms) {
    const [c0, r0, c1, r1] = squaresOf(box, zoom);
    for (let row = r0; row <= r1; row++) for (let column = c0; column <= c1; column++) all.push([zoom, column, row]);
  }
  return all;
}
export function countSquares(box, zooms = ZOOMS) {
  return zooms.reduce((n, z) => { const [c0, r0, c1, r1] = squaresOf(box, z); return n + (c1 - c0 + 1) * (r1 - r0 + 1); }, 0);
}
export function widened(box, miles) {
  const up = miles * MILE, aside = up / Math.max(.05, Math.cos(Math.max(Math.abs(box[0]), Math.abs(box[2])) * Math.PI / 180));
  // As the manifest will say it, so that what is drawn is what it says.
  return [Math.max(-85, box[0] - up), Math.max(-180, box[1] - aside), Math.min(85, box[2] + up), Math.min(180, box[3] + aside)].map(v => Number(v.toFixed(5)));
}
export function across(box) {
  const north = (box[2] - box[0]) / MILE, east = (box[3] - box[1]) / MILE * Math.cos((box[0] + box[2]) / 2 * Math.PI / 180);
  return [Math.max(1, Math.round(east)), Math.max(1, Math.round(north))];
}

// ---- Names.
export function plainName(text, most) {
  const apart = { ø: 'o', Ø: 'O', ł: 'l', Ł: 'L', đ: 'd', Đ: 'D', æ: 'ae', Æ: 'AE', ß: 'ss' };
  return [...text].map(c => apart[c] ?? c).join('').normalize('NFKD').replace(/\p{M}/gu, '').replace(/[^\x20-\x7e]/gu, ' ')
    .toUpperCase().trim().split(/\s+/).join(' ').slice(0, most).trim();
}
export function fileNameFor(name) {
  const slug = name.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '').slice(0, 24).replace(/^-+|-+$/g, '');
  return (slug && !/^\d+$/.test(slug) ? slug : ('pack-' + slug).slice(0, 24)) + '.map';
}

// ---- The map.
export async function deflated(bytes) {
  return new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(new CompressionStream('deflate'))).arrayBuffer());
}
export async function inflated(bytes) {
  return new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream('deflate'))).arrayBuffer());
}
const ascii = (text, long) => {
  if (!/^[\x0a\x20-\x7e]*$/.test(text) || text.length > long) throw Error('The words at the head of the file do not fit.');
  const out = new Uint8Array(long).fill(10);
  for (let i = 0; i < text.length; i++) out[i] = text.charCodeAt(i);
  return out;
};
export class MapFile {
  // Squares are given in inOrder()'s order, as their .565 bytes; equal ones are kept once.
  constructor({ name, box, date, zooms = ZOOMS }) {
    if (!name || name.length > NAME_MOST || !/^\d{4}-\d\d-\d\d$/.test(date)) throw Error('A map needs a short name and the day of its data.');
    Object.assign(this, { name, box, date, zooms });
    this.count = countSquares(box, zooms);
    this.at = Math.ceil((MANIFEST_MOST + 8 * this.count) / BLOCK);
    this.places = new DataView(new ArrayBuffer(8 * this.count));
    this.parts = []; this.had = new Map(); this.done = 0;
  }
  async add(square) {
    if (square.length !== SQUARE_BYTES || this.done >= this.count) throw Error('A square that does not belong.');
    const index = this.done++, digest = new Uint32Array(await crypto.subtle.digest('SHA-256', square)).join();
    let place = this.had.get(digest);
    if (!place) {
      const packed = await deflated(square);
      place = [this.at, packed.length];
      this.had.set(digest, place);
      const filled = new Uint8Array(Math.ceil(packed.length / BLOCK) * BLOCK);
      filled.set(packed);
      this.parts.push(filled);
      this.at += filled.length / BLOCK;
    }
    this.places.setUint32(index * 8, place[0], true);
    this.places.setUint32(index * 8 + 4, place[1], true);
  }
  manifest() {
    const b = this.box, z = this.zooms;
    return `lookout-map-pack=2\nname=${this.name}\nsouth=${b[0].toFixed(7)}\nwest=${b[1].toFixed(7)}\nnorth=${b[2].toFixed(7)}\neast=${b[3].toFixed(7)}\n`
      + `zooms=${z[0]}-${z.at(-1)}\nsquares=${this.count}\nbytes=${this.count * SQUARE_BYTES}\nsource-date=${this.date}\nstyle=${STYLE}\ncredit=${CREDIT}\n`;
  }
  blob() {
    if (this.done !== this.count) throw Error('The map is not whole.');
    const list = new Uint8Array(Math.ceil((MANIFEST_MOST + 8 * this.count) / BLOCK) * BLOCK);
    list.set(ascii(this.manifest(), MANIFEST_MOST));
    list.set(new Uint8Array(this.places.buffer), MANIFEST_MOST);
    return new Blob([list, ...this.parts], { type: 'application/octet-stream' });
  }
}

// ---- The cameras: which are taken, and which way they look, by tools/make_cameras.py's own rules.
export const PLATE_READER = 1, POLICE = 2, CITY = 4;             // CITY is counted apart here; the file has it as POLICE.
const COMPASS = Object.fromEntries('N NNE NE ENE E ESE SE SSE S SSW SW WSW W WNW NW NNW'.split(' ').map((w, i) => [w, i * 22.5]));
const NUMBER = '[+-]?[0-9]{1,3}(?:\\.[0-9]{1,9})?';
const WHOLE = new RegExp(`^${NUMBER}$`), RANGE = new RegExp(`^(${NUMBER}|[A-Z]{1,3})\\s*-\\s*(${NUMBER}|[A-Z]{1,3})$`);
const PLACE_OF = /^(?:the )?(?:city(?: and county)?|town(?:ship)?|village|borough|county) of [\p{L}\p{N}_]/iu;
const PLACE = /\b(?:city|town(?:ship)?|village|borough|county)\b/i;
const NOT_ITSELF = /\b(?:transport\w*|traffic|highways?|roads? (?:commission|department|dept|division)|d\.?o\.?t|toll(?:s|(?:way|road|bridge|booth|gate|plaza)s?)?|schools?|hospital|medical cent(?:er|re)|homeowners?|association|apartments?|condominiums?|chamber|llc|inc|ltd)\b/i;
const WIDER = /\b(?:state|federal|national|united states|universit\w*|colleges?)\b/i;
const turned = (v, m) => ((v % m) + m) % m;
function angle(text) {
  if (Object.hasOwn(COMPASS, text)) return COMPASS[text];
  return !WHOLE.test(text) || Math.abs(Number(text)) >= 720 ? null : turned(Number(text), 360);
}
function bearing(given) {
  const text = given.trim().toUpperCase(), between = RANGE.exec(text);
  let at = angle(text);
  if (at === null && between) {
    const one = angle(between[1]), other = angle(between[2]);
    if (one === null || other === null) return null;
    const turn = turned(other - one, 360);
    if (turn > 350 || (!turn && between[1] !== between[2])) return null;
    at = one + (turn <= 180 ? turn : turn - 360) / 2;
  }
  return at === null ? null : Math.floor(turned(at, 360) / 2) % 180;
}
export function bearings(tags) {
  for (const key of ['direction', 'camera:direction']) {
    const found = [...new Set((tags[key] ?? '').split(/[;,]/).map(bearing).filter(b => b !== null))];
    if (found.length) return found.slice(0, 5);
  }
  return [];
}
export function cameraKind(tags) {
  if (tags.man_made !== 'surveillance') return 0;
  const kinds = text => text.split(';').map(t => t.trim().toUpperCase());
  if (kinds(tags['surveillance:type'] ?? '').includes('ALPR')) return PLATE_READER;
  if (!kinds(tags['surveillance:type'] ?? 'camera').includes('CAMERA')) return 0;
  if (/\bpolice\b/i.test(tags.operator ?? '')) return POLICE;
  if (['surveillance', 'surveillance:zone'].some(k => kinds(tags[k] ?? '').includes('TRAFFIC'))) return 0;
  const operator = (tags.operator ?? '').trim(), sort = (tags['operator:type'] ?? '').trim().toLowerCase();
  if (!['', 'government', 'public'].includes(sort) || NOT_ITSELF.test(operator)) return 0;
  return PLACE_OF.test(operator) || (sort === 'government' && PLACE.test(operator) && !WIDER.test(operator)) ? CITY : 0;
}
// ---- Places of your own: tools/make_cameras.py's --spots, by its rules. A line for each: latitude, a comma, longitude, and after a
// second comma a note, which is not kept. What is wrong is told by the line's number, never by what is on it.
export const UNCONFIRMED = 3, SPOTS_MOST = 5000, NEAR_M = 40;
const DEGREES = /^[+-]?(?:\d+\.?\d*|\.\d+)$/;
export function ownPlaces(text) {
  const spots = [], lines = text.replace(/^\uFEFF/, '').split(/\r\n|\n|\r/);
  lines.forEach((line, i) => {
    if (!line.trim()) return;
    const [north, east] = line.replace(/[()"]/g, '').split(',').map(p => p.trim());
    if (!DEGREES.test(north ?? '') || !DEGREES.test(east ?? '')) {
      if (!i && !/\d/.test(line)) return;                        // Words alone at the top are what the columns are called.
      throw Error(`Line ${i + 1} of your places is not a latitude, a comma and a longitude.`);
    }
    if (Math.abs(north) > FURTHEST || Math.abs(east) > 180) throw Error(`Line ${i + 1} of your places is not on the map. Latitude comes first.`);
    spots.push({ lat: Number(north), lon: Number(east) });
  });
  if (spots.length > SPOTS_MOST) throw Error(`That is more than ${SPOTS_MOST.toLocaleString('en')} places.`);
  return spots;
}
const metres = (a, b) => Math.hypot((a.lat - b.lat) * 111320, (turned(a.lon - b.lon + 180, 360) - 180) * 111320 * Math.cos(a.lat * Math.PI / 180));
// Those at no camera and at no place already taken. The cameras are sorted into rows of a thousandth of a degree, so that not all are asked.
function apart(spots, cameras) {
  const rows = new Map(), row = p => Math.floor(p.lat * 1000), add = p => { const r = row(p); if (!rows.has(r)) rows.set(r, []); rows.get(r).push(p); };
  cameras.forEach(add);
  return spots.filter(s => { const near = [-1, 0, 1].some(d => (rows.get(row(s) + d) ?? []).some(p => metres(s, p) <= NEAR_M)); if (!near) add(s); return !near; });
}
// {lat, lon, tags} each, as the map server has them, and places of your own: {file, readers, police, city, own, left}.
export function camerasFile(area, date, nodes, places = []) {
  if (!area || area.length > AREA_MOST || !/^\d{4}-\d\d-\d\d$/.test(date)) throw Error('The camera file needs its area and its day.');
  const taken = nodes.map(n => ({ n, kind: cameraKind(n.tags ?? {}) })).filter(c => c.kind);
  const own = apart(places, taken.map(c => c.n));
  const rows = [...taken, ...own.map(n => ({ n, kind: UNCONFIRMED }))].map(({ n, kind }) => {
    const [x, y] = shares(n.lat, n.lon).map(v => Math.max(0, Math.min(0xFFFFFFFF, Math.floor(v * 4294967296))));
    return { x, y, key: keyOf(x, y), kind: kind === CITY ? POLICE : kind, looks: kind === UNCONFIRMED ? [] : bearings(n.tags) };
  });
  const many = k => taken.filter(c => c.kind === k).length;
  return { file: fileOf(area, date, rows), readers: many(PLATE_READER), police: many(POLICE), city: many(CITY), own: own.length, left: places.length - own.length };
}
const keyOf = (x, y) => Math.floor(y / 2 ** 20) * 4096 + Math.floor(x / 2 ** 20);
// What a camera file holds, row for row: {said, rows}.
function rowsOf(bytes) {
  const wrong = () => Error("The card's camera file is not whole. Tick Replace the cameras, or make it again.");
  const text = camerasHead(bytes) ? String.fromCharCode(...bytes.subarray(0, BLOCK)).trimEnd() : '', said = Object.fromEntries(text.split('\n').map(l => l.split(/=(.*)/s)));
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), rows = [], count = k => Number(said[k] ?? 0);
  let at = BLOCK;
  for (const [cells, many] of [[count('cells'), count('cameras')], [count('other-cells'), count('police') + count('unconfirmed')]]) {
    if (!many) continue;
    at = Math.ceil(at / BLOCK) * BLOCK + Math.ceil(cells * 12 / BLOCK) * BLOCK;
    if (!(at + many * 16 <= bytes.length)) throw wrong();
    for (let i = 0; i < many; i++, at += 16) {
      const x = view.getUint32(at, true), y = view.getUint32(at + 4, true);
      rows.push({ x, y, key: keyOf(x, y), kind: bytes[at + 8], looks: [...bytes.subarray(at + 10, at + 10 + bytes[at + 9])] });
    }
  }
  if (at !== bytes.length || rows.some(r => ![PLATE_READER, POLICE, UNCONFIRMED].includes(r.kind))) throw wrong();
  return { said, rows };
}
const placeOf = r => ({ lat: Math.atan(Math.sinh(Math.PI * (1 - 2 * r.y / 4294967296))) * 180 / Math.PI, lon: r.x / 4294967296 * 360 - 180 });
// The places nobody has confirmed in a card's camera file: its owner's own, and any the file had from elsewhere.
export const placesIn = bytes => rowsOf(bytes).rows.filter(r => r.kind === UNCONFIRMED).map(placeOf);
// Places of your own put with what a card's camera file holds already, whatever states it is for: {file, own, left}.
export function withPlaces(bytes, places) {
  const { said, rows } = rowsOf(bytes);
  const there = rows.map(placeOf), own = apart(places, there);
  for (const p of own) { const [x, y] = shares(p.lat, p.lon).map(v => Math.max(0, Math.min(0xFFFFFFFF, Math.floor(v * 4294967296)))); rows.push({ x, y, key: keyOf(x, y), kind: UNCONFIRMED, looks: [] }); }
  return { file: fileOf(said.area, said['source-date'], rows), own: own.length, left: places.length - own.length };
}
function fileOf(area, date, rows) {
  const order = (a, b) => a.key - b.key || a.y - b.y || a.x - b.x || a.kind - b.kind || lookOrder(a.looks, b.looks);
  const part = some => {
    some.sort(order);
    const cells = new Map();
    for (const r of some) cells.set(r.key, (cells.get(r.key) ?? 0) + 1);
    const start = Math.ceil(cells.size * 12 / BLOCK) * BLOCK, out = new Uint8Array(start + some.length * 16), view = new DataView(out.buffer);
    let at = 0, first = 0;
    for (const [key, count] of cells) { [key, first, count].forEach((v, i) => view.setUint32(at + 4 * i, v, true)); at += 12; first += count; }
    some.forEach((r, i) => {
      const o = start + 16 * i;
      view.setUint32(o, r.x, true); view.setUint32(o + 4, r.y, true);
      out[o + 8] = r.kind; out[o + 9] = r.looks.length;
      out.fill(255, o + 10, o + 15); out.set(r.looks, o + 10);
    });
    return { cells: cells.size, bytes: out };
  };
  const readers = rows.filter(r => r.kind === PLATE_READER), others = rows.filter(r => r.kind !== PLATE_READER), one = part(readers), two = part(others);
  let head = `lookout-cameras=1\nsource-date=${date}\narea=${area}\ncredit=${CREDIT}\ncells=${one.cells}\ncameras=${readers.length}\n`;
  if (others.length) head += `other-cells=${two.cells}\npolice=${others.filter(r => r.kind === POLICE).length}\nunconfirmed=${others.filter(r => r.kind === UNCONFIRMED).length}\n`;
  const firstLong = others.length ? Math.ceil(one.bytes.length / BLOCK) * BLOCK : one.bytes.length;
  const file = new Uint8Array(BLOCK + firstLong + (others.length ? two.bytes.length : 0));
  file.set(ascii(head, BLOCK)); file.set(one.bytes, BLOCK);
  if (others.length) file.set(two.bytes, BLOCK + firstLong);
  return file;
}
function lookOrder(a, b) {
  for (let i = 0; i < Math.min(a.length, b.length); i++) if (a[i] !== b[i]) return a[i] - b[i];
  return a.length - b.length;
}
// What a map already on a card says of itself: {name, box, zooms, date}, or null.
export function mapHead(bytes) {
  const text = String.fromCharCode(...bytes.subarray(0, MANIFEST_MOST));
  if (!text.startsWith('lookout-map-pack=2\n')) return null;
  const said = Object.fromEntries(text.trimEnd().split('\n').map(l => [l.slice(0, l.indexOf('=')), l.slice(l.indexOf('=') + 1)]));
  const box = ['south', 'west', 'north', 'east'].map(k => Number(said[k] ?? NaN)), zooms = [];
  for (const part of (said.zooms ?? '').split(',')) { const [low, high = low] = part.split('-').map(Number); for (let z = low; z <= high && z <= DEEPEST; z++) zooms.push(z); }
  return box.every(Number.isFinite) && zooms.length ? { name: said.name ?? '', box, zooms, date: said['source-date'] ?? '' } : null;
}
// How a map on the card lies to a new one: 'apart', 'meets', 'inside' (the new one has all of it) or 'round' (it has all of the new one).
export function lies(old, box, zooms = ZOOMS) {
  const [s, w, n, e] = old.box, [S, W, N, E] = box;
  if (s >= N || n <= S || w >= E || e <= W) return 'apart';
  if (s >= S && n <= N && w >= W && e <= E && old.zooms.every(z => zooms.includes(z))) return 'inside';
  return s <= S && n >= N && w <= W && e >= E && zooms.every(z => old.zooms.includes(z)) ? 'round' : 'meets';
}
// What a camera file already on a card says of itself, or null.
export function camerasHead(bytes) {
  const text = String.fromCharCode(...bytes.subarray(0, BLOCK));
  if (!text.startsWith('lookout-cameras=')) return null;
  const said = Object.fromEntries(text.trimEnd().split('\n').map(l => [l.slice(0, l.indexOf('=')), l.slice(l.indexOf('=') + 1)]));
  return { area: said.area ?? '', own: Number(said.unconfirmed ?? 0) };
}
