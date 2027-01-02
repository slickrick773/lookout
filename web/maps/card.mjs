// Puts the files in the card's maps folder and reads each back. Nothing else on the card is touched.
import { camerasHead, lies, mapHead } from './map_file.mjs';
export const MAPS_MOST = 16;
const missing = error => error?.name === 'NotFoundError' || error?.name === 'TypeMismatchError';
const folderIn = async (root, name) => { try { return await root.getDirectoryHandle(name); } catch (e) { if (missing(e)) return null; throw e; } };
// What was picked: its maps folder if it has one, whether Lookout has used it, its maps, and the camera file there.
export async function lookAt(root) {
  const names = [];
  for await (const [name] of root.entries()) { names.push(name.toLowerCase()); if (names.length > 500) break; }
  if (['users', 'applications', 'windows', 'library', 'documents', 'desktop', 'downloads'].filter(n => names.includes(n)).length >= 2) throw Error('That is a folder of this computer, not the card.');
  const itself = root.name.toLowerCase() === 'maps', maps = itself ? root : await folderIn(root, 'maps'), held = [];   // The maps folder itself will do.
  let cameras = null;
  if (maps) for await (const [name, entry] of maps.entries()) {
    if (name.startsWith('.')) continue;
    if (entry.kind === 'file' && /\.map$/i.test(name)) held.push({ file: name, ...mapHead(new Uint8Array(await (await entry.getFile()).slice(0, 1024).arrayBuffer())) });
    if (entry.kind === 'file' && name.toLowerCase() === 'cameras.cam') {
      cameras = camerasHead(new Uint8Array(await (await entry.getFile()).slice(0, 512).arrayBuffer()));
      if (cameras) Object.defineProperty(cameras, 'whole', { value: async () => new Uint8Array(await (await entry.getFile()).arrayBuffer()) });
    }
  }
  // Windows calls a whole drive a bare slash.
  return { name: /^[\\/]?$/.test(root.name) ? '' : root.name, known: itself || names.some(n => LOOKOUTS.includes(n)), held, cameras };
}
// What a new map does to those on the card: the name it goes under, which it replaces, those it covers whole, one that covers it, those it meets.
export function among(held, file, box) {
  const same = name => held.find(h => h.file.toLowerCase() === name), apart = h => h.box && lies(h, box) === 'apart';
  let name = file;
  for (let n = 2; same(name) && apart(same(name)); n++) name = file.replace(/\.map$/, `-${n}.map`);   // Another town of that name keeps its own.
  const others = held.filter(h => h.box && h.file.toLowerCase() !== name), by = how => others.filter(h => lies(h, box) === how);
  return { name, again: same(name) ?? null, inside: by('inside'), round: by('round'), meets: by('meets') };
}
export async function takeOff(root, file) {
  await (await folderOf(root)).removeEntry(file);
}
const folderOf = root => root.name.toLowerCase() === 'maps' ? root : root.getDirectoryHandle('maps', { create: true });
export const LOOKOUTS = ['lookout', 'maps', 'vendors.bin', 'lookout_card.json', 'lookout_upload.cfg', 'lookout_node_1.bin'];
export async function sameBytes(one, other, said = () => {}) {
  if (one.size !== other.size) return false;
  const step = 4 << 20;
  for (let at = 0; at < one.size; at += step) {
    const [a, b] = (await Promise.all([one, other].map(f => f.slice(at, at + step).arrayBuffer()))).map(v => new Uint8Array(v));
    for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
    said(Math.min(1, (at + step) / one.size));
  }
  return true;
}
// The browser writes beside the old file and swaps at the end, so an old map is whole until the new one is.
export async function putFile(root, name, blob, said = () => {}) {
  const maps = await folderOf(root), entry = await maps.getFileHandle(name, { create: true }), out = await entry.createWritable();
  try {
    const step = 1 << 20;
    for (let at = 0; at < blob.size; at += step) { await out.write(blob.slice(at, at + step)); said('Copying', Math.min(1, (at + step) / blob.size)); }
  } catch (error) { await out.abort().catch(() => {}); throw error; }
  said('Finishing', 1);
  await out.close();
  if (!await sameBytes(blob, await (await maps.getFileHandle(name)).getFile(), part => said('Checking', part))) throw Error(`${name} did not read back the same. Try again, or use another card.`);
}
export function cardTrouble(error) {
  return { QuotaExceededError: 'The card is full. Make room on it and press Save again.', NoModificationAllowedError: 'The card cannot be written. If its holder has a small switch, slide it off LOCK.',
    NotAllowedError: 'The browser was not given leave to write to the card. Press Save again and choose Allow.', InvalidStateError: 'The card changed under the page. Press Save again.',
    NotFoundError: 'The card is gone. Put it in again and press Save.' }[error?.name] ?? String(error?.message ?? error);
}
