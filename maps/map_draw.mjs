// Draws a map's squares on a canvas, in the look of tools/render_squares.py: its colours, widths, order and zooms, and its roads' names.
import { SIDE, shares, squaresOf } from './map_file.mjs';
const GROUND = '#161B21', WATER = '#102C42', GREEN = '#162A1E', BUILDING = '#20272F', RAIL = '#4A4052';
export const ROADS = {
  motorway: [0, '#D8983C', 4.0], trunk: [0, '#D8983C', 3.6], motorway_link: [1, '#C88C3C', 2.0], trunk_link: [1, '#C88C3C', 2.0],
  primary: [2, '#C4C8C8', 3.2], primary_link: [2, '#C4C8C8', 1.8], secondary: [3, '#A8AEB4', 2.8], secondary_link: [3, '#A8AEB4', 1.6],
  tertiary: [4, '#949BA3', 2.4], tertiary_link: [4, '#949BA3', 1.4], residential: [5, '#7C848E', 1.9], unclassified: [5, '#7C848E', 1.9],
  living_street: [5, '#7C848E', 1.6], service: [6, '#4A525C', 1.0], track: [6, '#4A525C', .9],
};
const ROAD_FROM = [0, 11, 0, 11, 12, 14, 15], BUILDINGS_FROM = 16, REACH = 8;
const RAILS = ['rail', 'light_rail', 'subway', 'tram'];
export const WATER_LINES = { river: 2.4, canal: 1.6, stream: .8, shore: 1.0 };
export const GREENS = { leisure: ['park', 'nature_reserve', 'golf_course', 'pitch'], landuse: ['forest', 'grass', 'meadow', 'cemetery', 'recreation_ground'], natural: ['wood', 'scrub', 'grassland'] };
export const WATERS = { natural: ['water'], waterway: ['riverbank'], landuse: ['reservoir', 'basin'] };
export const K = { GREEN: 0, WATER: 1, LINE: 2, BUILDING: 3, RAIL: 4, ROAD: 5 };

export function kindOf(tags) {
  if (Object.hasOwn(ROADS, tags.highway ?? '') && tags.area !== 'yes') return [K.ROAD, tags.highway];
  if (RAILS.includes(tags.railway) && tags.tunnel !== 'yes') return [K.RAIL, ''];
  if (Object.hasOwn(WATER_LINES, tags.waterway ?? '')) return [K.LINE, tags.waterway];
  for (const [key, value] of Object.entries(tags)) {
    if (WATERS[key]?.includes(value)) return [K.WATER, ''];
    if (GREENS[key]?.includes(value)) return [K.GREEN, ''];
  }
  return tags.building && tags.building !== 'no' ? [K.BUILDING, ''] : null;
}
const lineOf = geometry => {
  const held = geometry.filter(Boolean), x = new Float64Array(held.length), y = new Float64Array(held.length);
  held.forEach((p, i) => { [x[i], y[i]] = shares(p.lat, p.lon); });
  return [x, y];
};
// Ways joined end to end into rings by where they meet: [closed, what could not be closed].
export function ringsOf(chains) {
  const same = (a, b) => a.lat === b.lat && a.lon === b.lon, left = chains.filter(c => c.length >= 2), closed = [], loose = [];
  while (left.length) {
    let ring = left.pop(), grew = true;
    while (!same(ring[0], ring.at(-1)) && grew) {
      grew = false;
      for (let i = 0; i < left.length; i++) {
        const other = left[i], end = ring.at(-1);
        if (same(other[0], end)) ring = ring.concat(other.slice(1));
        else if (same(other.at(-1), end)) ring = ring.concat(other.slice(0, -1).reverse());
        else if (same(other.at(-1), ring[0])) ring = other.concat(ring.slice(1));
        else if (same(other[0], ring[0])) ring = [...other].reverse().concat(ring.slice(1));
        else continue;
        left.splice(i, 1); grew = true;
        break;
      }
    }
    (same(ring[0], ring.at(-1)) && ring.length >= 4 ? closed : loose).push(ring);
  }
  return [closed, loose];
}
// What the map server's answers hold that is drawn: ways, and areas of several rings.
// Answers come in parts, each added to `into`; inOrderOfNumber() puts them as one answer would be.
export const nothing = () => ({ ways: [], areas: [], had: new Set() });
export const inOrderOfNumber = ({ ways, areas }) => ({ ways: ways.sort((a, b) => a.id - b.id), areas: areas.sort((a, b) => a.id - b.id) });
export function readElements(elements, into = nothing()) {
  const { ways, areas, had } = into;
  for (const e of elements) {
    if (had.has(e.type + e.id)) continue;
    had.add(e.type + e.id);
    const what = kindOf(e.tags ?? {});
    if (!what) continue;
    if (e.type === 'way' && e.geometry) {
      const line = lineOf(e.geometry);
      if (line[0].length < 2) continue;
      const way = { id: e.id, kind: what[0], detail: what[1], line };
      if (what[0] === K.ROAD && (e.tags.name || e.tags.ref)) Object.assign(way, { name: e.tags.name ?? '', number: e.tags.ref ?? '', places: e.geometry.filter(Boolean).map(p => [p.lat, p.lon]) });
      ways.push(way);
    } else if (e.type === 'relation' && e.members && (what[0] === K.WATER || what[0] === K.GREEN)) {
      const [closed, loose] = ringsOf(e.members.filter(m => m.type === 'way' && m.geometry).map(m => m.geometry.filter(Boolean)));
      if (closed.length) areas.push({ id: e.id, kind: what[0], rings: closed.map(lineOf) });
      if (what[0] === K.WATER) for (const l of loose) ways.push({ id: e.id, kind: K.LINE, detail: 'shore', line: lineOf(l) });
    }
  }
  return into;
}
// A closed ring cut to one side of a line across or down: keeps where sign * (value - edge) >= 0.
function cut([x, y], down, edge, sign) {
  const n = x.length, v = down ? y : x, ox = [], oy = [];
  for (let i = 0; i < n; i++) {
    const j = (i + 1) % n, a = sign * (v[i] - edge) >= 0, b = sign * (v[j] - edge) >= 0;
    if (a) { ox.push(x[i]); oy.push(y[i]); }
    if (a !== b) {
      const t = (edge - v[i]) / (v[j] - v[i]);
      ox.push(down ? x[i] + (x[j] - x[i]) * t : edge); oy.push(down ? edge : y[i] + (y[j] - y[i]) * t);
    }
  }
  return [ox, oy];
}
const between = (rings, down, low, high) => rings.map(r => cut(cut(r, down, low, 1), down, high, -1)).filter(r => r[0].length >= 3);

// Roads' names, placed and drawn by the rules of tools/render_squares.py, which says what each number is.
export const LETTERS = '00000004444044aaa0000aavavaa4vkv5v4op248j3ciiclid4440000244444284444480level0044v4400000cc4000u00000000cc122488gehhlhhe4s4444vu11eggv'
  + 'u11e11uiiiv222vgu111uegguhhev112244ehhehheehhf11e0cc0cc00cc0cc4024842000u0u000842480u116404vhnlngvehhhvhhuhhuhhuvgggggvuhhhhhuvgguggv'
  + 'vggugggvggnhhvhhhvhhhv44444v71111hvhikokihggggggvhrrlhhhhppljjhvhhhhhvvhhvgggvhhhljvvhhvkihvggv11vv444444hhhhhhvhhhhaa4hhhlrrhhha4ahh'
  + 'hhhv444v1248gve88888eg884221e22222e4ah0000000000v842000000e1fhfggmphhu00egghe11djhhf00ehvge698s88800fhf1eggmphhh40c444e20622icggikoki'
  + 'c44444e00qllhh00mphhh00ehhhe00uhugg00fhf1100mpggg00ege1u88s889600hhhjd00hhha400hhlla00ha4ah00hhf1e00v248v244844244444448442448008l200';
const SHORT = { STREET: 'ST', AVENUE: 'AVE', ROAD: 'RD', DRIVE: 'DR', LANE: 'LN', COURT: 'CT', BOULEVARD: 'BLVD', PLACE: 'PL', CIRCLE: 'CIR', HIGHWAY: 'HWY', PARKWAY: 'PKWY',
  TERRACE: 'TER', TRAIL: 'TRL', EXPRESSWAY: 'EXPY', NORTH: 'N', SOUTH: 'S', EAST: 'E', WEST: 'W', COUNTY: 'CO' };
const NAME_FROM = { 0: 11, 2: 13, 3: 14, 4: 15, 5: 15 }, DOT = 1.7, EDGE = 2.6, NAME_INK = '#FFFFFF', NAME_EDGE = '#0A0E12', NAME_MOST = 26, NAMES_APART = 30, AGAIN = 260, NAME_MARGIN = .02;
export function short(name) {
  const words = name.normalize('NFKD').toUpperCase().replace(/[^ -~]/g, '').split(' ').filter(Boolean);
  return words.map(w => words.length > 1 && Object.hasOwn(SHORT, w) ? SHORT[w] : w).join(' ');
}
function joined(lines) {
  const ends = new Map(), used = lines.map(() => false), key = p => p[0] + ',' + p[1], out = [];
  lines.forEach((line, i) => { for (const p of [line[0], line.at(-1)]) (ends.get(key(p)) ?? ends.set(key(p), []).get(key(p))).push(i); });
  const more = chain => {
    for (;;) {
      const last = key(chain.at(-1)), i = ends.get(last).find(n => !used[n]);
      if (i === undefined) return chain;
      used[i] = true;
      const next = key(lines[i][0]) === last ? lines[i] : [...lines[i]].reverse();
      for (let n = 1; n < next.length; n++) chain.push(next[n]);
    }
  };
  lines.forEach((line, i) => { if (!used[i]) { used[i] = true; out.push(more(more([...line]).reverse())); } });
  return out;
}
const along = (at, run, v) => {
  let low = 0, high = run.length - 1;
  while (high - low > 1) { const m = low + high >> 1; if (run[m] <= at) low = m; else high = m; }
  return run[high] === run[low] ? v[low] : v[low] + (v[high] - v[low]) * (at - run[low]) / (run[high] - run[low]);
};
// By "column,row": [words, middle x, middle y, cosine, sine, length].
export function namesAt(ways, [south, west, north, east], zoom) {
  const byName = new Map(), whole = SIDE * 2 ** zoom, inside = m => ([lat, lon]) => lat >= south - m && lat <= north + m && lon >= west - m && lon <= east + m;
  for (const way of ways) {
    if (!way.places) continue;
    const order = ROADS[way.detail][0];
    if (zoom < (NAME_FROM[order] ?? 99)) continue;
    const number = way.number.split(';')[0], words = short(order === 0 && number ? number : way.name || number);
    if (!words || words.length > NAME_MOST || !way.places.some(inside(0))) continue;
    const line = way.places.filter(inside(NAME_MARGIN)), k = order + words;
    if (line.length >= 2) (byName.get(k) ?? byName.set(k, { order, words, lines: [] }).get(k)).lines.push(line);
  }
  const wants = [], taken = new Map(), last = new Map(), out = new Map();
  for (const { order, words, lines } of byName.values()) {
    const long = (words.length * 6 - 1) * DOT;
    for (const chain of joined(lines)) {
      const at = chain.map(([lat, lon]) => shares(lat, lon)), x = at.map(p => p[0] * whole), y = at.map(p => p[1] * whole), run = [0];
      for (let i = 1; i < x.length; i++) run.push(run[i - 1] + Math.hypot(x[i] - x[i - 1], y[i] - y[i - 1]));
      if (run.at(-1) >= long + 10) wants.push({ order, size: Math.floor(run.at(-1)), words, n: wants.length, long, x, y, run });
    }
  }
  wants.sort((a, b) => a.order - b.order || b.size - a.size || (a.words < b.words ? -1 : a.words > b.words ? 1 : a.n - b.n));
  for (const { words, long, x, y, run } of wants) {
    const end = run.at(-1), count = Math.max(1, Math.floor(end / 300));
    for (let k = 0; k < count; k++) for (const shift of [0, 40, -40, 80, -80]) {
      const middle = end * (k + .5) / count + shift;
      if (middle - long / 2 < 2 || middle + long / 2 > end - 2) continue;
      const px = [], py = [];
      for (let i = 0; i < 9; i++) { const at = middle - long / 2 + long * i / 8; px.push(along(at, run, x)); py.push(along(at, run, y)); }
      const dx = px[8] - px[0], dy = py[8] - py[0], far = Math.hypot(dx, dy);
      if (far < long * .97 || px.some((v, i) => Math.abs((v - px[0]) * dy - (py[i] - py[0]) * dx) > 4 * far)) continue;
      const cx = (px[0] + px[8]) / 2, cy = (py[0] + py[8]) / 2, before = last.get(words) ?? [];
      if (before.some(([u, v]) => Math.hypot(cx - u, cy - v) < AGAIN)) continue;
      let c = dx / far, s = dy / far;
      if (c < -.01 || c < .01 && s < 0) { c = -c; s = -s; }
      const spots = [], cell = (a, b) => Math.floor(a / 32) + ',' + Math.floor(b / 32);
      for (let i = 0; i <= Math.floor(long / 8); i++) spots.push([cx + c * (8 * i - long / 2), cy + s * (8 * i - long / 2)]);
      spots.push([cx + c * long / 2, cy + s * long / 2]);
      if (spots.some(([a, b]) => [-32, 0, 32].some(i => [-32, 0, 32].some(j => (taken.get(cell(a + i, b + j)) ?? []).some(([u, v]) => (a - u) ** 2 + (b - v) ** 2 < NAMES_APART ** 2))))) continue;
      last.set(words, [...before, [cx, cy]]);
      for (const [a, b] of spots) (taken.get(cell(a, b)) ?? taken.set(cell(a, b), []).get(cell(a, b))).push([a, b]);
      const half = 3.5 * DOT + EDGE + 1, w = Math.abs(c) * long / 2 + Math.abs(s) * half + 2, h = Math.abs(s) * long / 2 + Math.abs(c) * half + 2;
      for (let column = Math.floor((cx - w) / SIDE); column <= Math.floor((cx + w) / SIDE); column++) for (let row = Math.floor((cy - h) / SIDE); row <= Math.floor((cy + h) / SIDE); row++)
        (out.get(column + ',' + row) ?? out.set(column + ',' + row, []).get(column + ',' + row)).push([words, cx, cy, c, s, long]);
      break;
    }
  }
  return out;
}
function writeName(ctx, [words, cx, cy, c, s, long]) {
  for (const [grow, colour] of [[EDGE, NAME_EDGE], [0, NAME_INK]]) {
    ctx.beginPath();
    for (let i = 0; i < words.length; i++) for (let line = 0; line < 7; line++) {
      const bits = parseInt(LETTERS[(words.charCodeAt(i) - 32) * 7 + line], 32).toString(2).padStart(5, '0');
      for (const run of bits.matchAll(/1+/g)) {
        const x0 = (i * 6 + run.index) * DOT - long / 2 - grow, x1 = (i * 6 + run.index + run[0].length) * DOT - long / 2 + grow, y0 = (line - 3.5) * DOT - grow, y1 = (line - 2.5) * DOT + grow;
        [[x0, y0], [x1, y0], [x1, y1], [x0, y1]].forEach(([x, y], n) => ctx[n ? 'lineTo' : 'moveTo'](cx + c * x - s * y, cy + s * x + c * y));
        ctx.closePath();
      }
    }
    ctx.fillStyle = colour; ctx.fill('nonzero');
  }
}

// Every square of `box` at `zoom`, rows from the north and columns from the west, to `each(square's 131,072 bytes)`.
export async function drawSquares(drawn, box, zoom, each, canvas) {
  const [c0, r0, c1, r1] = squaresOf(box, zoom), whole = SIDE * 2 ** zoom, scale = 2 ** ((zoom - 14) / 2);
  const buckets = new Map(), put = (c, r, item) => { const k = r * 2 ** zoom + c; (buckets.get(k) ?? buckets.set(k, []).get(k)).push(item); };
  for (const { kind, detail, line } of drawn.ways) {
    if (kind === K.BUILDING && zoom < BUILDINGS_FROM || kind === K.ROAD && zoom < ROAD_FROM[ROADS[detail][0]]) continue;
    const x = line[0].map(v => v * whole), y = line[1].map(v => v * whole);
    let left = Infinity, right = -Infinity, top = Infinity, bottom = -Infinity;
    for (let i = 0; i < x.length; i++) { left = Math.min(left, x[i]); right = Math.max(right, x[i]); top = Math.min(top, y[i]); bottom = Math.max(bottom, y[i]); }
    if ([K.GREEN, K.WATER, K.BUILDING].includes(kind) && right - left < 1.5 && bottom - top < 1.5) continue;
    const item = { kind, detail, rings: [[x, y]] }, at = v => Math.floor(v / SIDE);
    for (let c = Math.max(c0, at(left - REACH)); c <= Math.min(c1, at(right + REACH)); c++)
      for (let r = Math.max(r0, at(top - REACH)); r <= Math.min(r1, at(bottom + REACH)); r++) put(c, r, item);
  }
  for (const { kind, rings } of drawn.areas) {
    const near = between(between(rings.map(([x, y]) => [x.map(v => v * whole), y.map(v => v * whole)]), false, c0 * SIDE - REACH, (c1 + 1) * SIDE + REACH), true, r0 * SIDE - REACH, (r1 + 1) * SIDE + REACH);
    for (let r = r0; near.length && r <= r1; r++) {
      const band = between(near, true, r * SIDE - REACH, (r + 1) * SIDE + REACH);
      for (let c = c0; band.length && c <= c1; c++) {
        const part = between(band, false, c * SIDE - REACH, (c + 1) * SIDE + REACH);
        if (part.length) put(c, r, { kind, detail: '', rings: part });
      }
    }
  }
  const names = namesAt(drawn.ways, box, zoom);
  const ctx = canvas.getContext('2d', { alpha: false, willReadFrequently: true });
  const trace = ([x, y]) => { ctx.moveTo(x[0], y[0]); for (let i = 1; i < x.length; i++) ctx.lineTo(x[i], y[i]); };
  const stroke = line => { ctx.beginPath(); trace(line); ctx.stroke(); };
  ctx.lineCap = ctx.lineJoin = 'round';
  for (let r = r0; r <= r1; r++) for (let c = c0; c <= c1; c++) {
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    ctx.fillStyle = GROUND; ctx.fillRect(0, 0, SIDE, SIDE);
    const items = buckets.get(r * 2 ** zoom + c) ?? [];
    ctx.translate(-c * SIDE, -r * SIDE);
    for (const [kind, colour] of [[K.GREEN, GREEN], [K.WATER, WATER], [K.BUILDING, BUILDING]]) {
      ctx.fillStyle = colour;
      for (const item of items) if (item.kind === kind) {
        ctx.beginPath();
        for (const ring of item.rings) if (ring[0].length >= 3) { trace(ring); ctx.closePath(); }
        ctx.fill('evenodd');
      }
    }
    ctx.strokeStyle = WATER;
    for (const item of items) if (item.kind === K.LINE) { ctx.lineWidth = Math.max(.6, WATER_LINES[item.detail] * scale); stroke(item.rings[0]); }
    ctx.strokeStyle = RAIL; ctx.lineWidth = Math.max(.6, .9 * scale); ctx.setLineDash([4 * Math.max(1, scale), 3 * Math.max(1, scale)]);
    for (const item of items) if (item.kind === K.RAIL) stroke(item.rings[0]);
    ctx.setLineDash([]);
    for (let order = 6; order >= 0; order--) {                   // The least first: each class's dark edge, then its colour.
      const roads = items.filter(i => i.kind === K.ROAD && ROADS[i.detail][0] === order);
      for (const edge of [true, false]) for (const road of roads) {
        const [, colour, wide] = ROADS[road.detail], width = Math.max(.7, wide * scale);
        if (edge && width < 2) continue;
        ctx.strokeStyle = edge ? GROUND : colour; ctx.lineWidth = edge ? width + 1.6 : width;
        stroke(road.rings[0]);
      }
    }
    for (const name of names.get(c + ',' + r) ?? []) writeName(ctx, name);
    const from = ctx.getImageData(0, 0, SIDE, SIDE).data, to = new Uint8Array(SIDE * SIDE * 2);
    for (let i = 0, o = 0; i < from.length; i += 4, o += 2) {
      const v = (from[i] & 0xF8) << 8 | (from[i + 1] & 0xFC) << 3 | from[i + 2] >> 3;
      to[o] = v & 255; to[o + 1] = v >> 8;
    }
    await each(to);
  }
}
