// The page's questions to the two public OpenStreetMap servers. Each is asked only when a button is pressed.
import { GREENS, ROADS, WATERS } from './map_draw.mjs';
export const TOWNS = 'https://nominatim.openstreetmap.org/search', DATA = 'https://overpass-api.de/api/interpreter';
export class Busy extends Error {}
const any = list => `"^(${list.join('|')})$"`;
export function groundQuery(box) {
  const areas = {};
  for (const set of [GREENS, WATERS]) for (const [key, values] of Object.entries(set)) (areas[key] ??= []).push(...values);
  const lines = [`way[highway~${any(Object.keys(ROADS))}];`, 'way[railway~"^(rail|light_rail|subway|tram)$"];', 'way[waterway~"^(river|canal|stream)$"];'];
  for (const [key, values] of Object.entries(areas)) lines.push(`way[${key}~${any(values)}];`, `relation[type=multipolygon][${key}~${any(values)}];`);
  return `[out:json][timeout:120][maxsize:536870912][bbox:${box.join()}];(${lines.join('')})->.a;way.a;out tags geom qt;relation.a;out body geom qt;`;
}
export const countQuery = box => `[out:json][timeout:60][bbox:${box.join()}];way[building][building!=no];out count;`;
// A box in side by side parts, each of about BUILDINGS_A_PART buildings; a way over an edge comes in both and is taken once.
export const BUILDINGS_A_PART = 60000, BUILDINGS_MOST = 400000;
export function partsOf([south, west, north, east], buildings) {
  const n = Math.max(1, Math.ceil(Math.sqrt(buildings / BUILDINGS_A_PART))), at = (a, b, i) => Number((a + (b - a) * i / n).toFixed(6)), parts = [];
  for (let r = 0; r < n; r++) for (let c = 0; c < n; c++) parts.push([at(south, north, r), at(west, east, c), at(south, north, r + 1), at(west, east, c + 1)]);
  return parts;
}
export const buildingQuery = box => `[out:json][timeout:120][maxsize:536870912][bbox:${box.join()}];way[building][building!=no];out tags geom qt;`;
// The whole state's, and those over its border that the map reaches.
export const cameraQuery = (state, box) => state ? `[out:json][timeout:90];area["ISO3166-2"="${state}"]->.a;(node[man_made=surveillance](area.a);node[man_made=surveillance](${box.join()}););out;`
  : `[out:json][timeout:90][bbox:${box.join()}];node[man_made=surveillance];out;`;
const wait = ms => new Promise(done => setTimeout(done, ms));
// An answer that stopped part way says so only in a remark: it is not taken for a whole one.
export async function ask(query, said = () => {}, waits = [15, 40], get = fetch, pause = wait) {
  for (let turn = 0; ; turn++) {
    let why;
    try {
      const answer = await get(DATA, { method: 'POST', body: new URLSearchParams({ data: query }) });
      if (answer.ok) {
        const got = await answer.json();
        if (!got.remark && Array.isArray(got.elements) && /^\d{4}-\d\d-\d\dT/.test(got.osm3s?.timestamp_osm_base ?? '')) return { elements: got.elements, date: got.osm3s.timestamp_osm_base.slice(0, 10) };
        why = 'The map server stopped part way.';
      } else if ([429, 502, 503, 504].includes(answer.status)) why = 'The map server is busy.';
      else throw Error(`The map server said no (${answer.status}).`);
    } catch (error) {
      if (!(error instanceof TypeError || error instanceof SyntaxError)) throw error;
      why = 'The map server did not answer.';
    }
    if (turn >= waits.length) throw new Busy(why + ' Wait a minute and press Make my map again: it goes on from where it was.');
    for (let left = waits[turn]; left > 0; left--) { said(`${why} Trying again in ${left} seconds…`); await pause(1000); }
  }
}
export async function findTowns(text, get = fetch) {
  let answer;
  try { answer = await get(TOWNS + '?' + new URLSearchParams({ format: 'jsonv2', limit: 8, featureType: 'settlement', addressdetails: 1, 'accept-language': 'en', q: text })); }
  catch { throw new Busy('The town search did not answer. Check that you are online and press Find again.'); }
  if (!answer.ok) throw new Busy('The town search is busy. Wait a minute and press Find again.');
  const seen = new Set();
  return (await answer.json()).map(t => {
    const [south, north, west, east] = t.boundingbox.map(Number), a = t.address ?? {};
    return { name: t.name, line: [t.name, a.county, a.state, a.country].filter((v, i, all) => v && all.indexOf(v) === i).join(', '), box: [south, west, north, east], mid: [Number(t.lat), Number(t.lon)],
      state: a['ISO3166-2-lvl4'] ?? '', stateName: a.state ?? '' };
  }).filter(t => t.name && !seen.has(t.line) && seen.add(t.line));
}
