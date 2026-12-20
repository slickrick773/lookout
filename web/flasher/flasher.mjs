// SPDX-License-Identifier: MIT
// What the flasher decides from what it reads and what it is given. No browser
// and no board here, so it runs under `node --test web/flasher/test/`.
// parseTable, describeApp and readInBlocks are the ESP32-C5-BSP web doctor's
// (web/doctor/doctor.mjs), unchanged in what they do.

export const BOOTLOADER_AT = 0x2000;   // On the C5 the ROM loads the bootloader from here, not from 0.
export const TABLE_AT = 0x8000;
export const TABLE_SIZE = 0xC00;
export const IMAGE_MAGIC = 0xE9;
export const SAVE_SIZE = 0x10000;      // The first 64 KB: bootloader, table, saved settings, start-up choice.
// What a pack is for, and the number a node image's own mark gives its board.
export const KINDS = ['handheld', 'xiao', 'tdongle'];
export const KIND_NAMES = { handheld: 'Lookout handheld (Waveshare ESP32-C5-Touch-LCD-3.5)', xiao: 'Lookout node (Seeed XIAO ESP32-C5)',
  tdongle: 'Lookout node (LilyGO T-Dongle C5)' };
export const NODE_BOARD = { xiao: 1, tdongle: 2 };

function text(raw, at, n) {
  let out = '';
  for (let i = at; i < at + n && i < raw.length && raw[i] !== 0; i++) out += raw[i] < 0x80 ? String.fromCharCode(raw[i]) : '?';
  return out;
}

// The partitions in a table, or null if this is not a table.
export function parseTable(raw) {
  if (!raw || raw.length < 32 || raw[0] !== 0xAA || raw[1] !== 0x50) return null;
  const view = new DataView(raw.buffer, raw.byteOffset, raw.byteLength), found = [];
  for (let at = 0; at + 32 <= raw.length; at += 32) {
    if (raw[at] !== 0xAA || raw[at + 1] !== 0x50) break;
    found.push({ label: text(raw, at + 12, 16), type: raw[at + 2], subtype: raw[at + 3],
      offset: view.getUint32(at + 4, true), size: view.getUint32(at + 8, true) });
  }
  return found.length ? found : null;
}

export const appsIn = table => (table || []).filter(p => p.type === 0);
export const findPart = (table, label) => (table || []).find(p => p.label === label) || null;

// What a program says about itself, or null if these bytes are not a program.
export function describeApp(raw) {
  if (!raw || !raw.length || raw[0] !== IMAGE_MAGIC) return null;
  if (raw.length >= 0x90 && raw[0x20] === 0x32 && raw[0x21] === 0x54 && raw[0x22] === 0xCD && raw[0x23] === 0xAB)
    return { version: text(raw, 0x30, 32), name: text(raw, 0x50, 32), built: (text(raw, 0x80, 16) + ' ' + text(raw, 0x70, 16)).trim() };
  return { name: '', version: '', built: '' };
}

// The last three bytes of a MAC address, lowercase with colons: "aa:bb:cc".
export function tailOf(address) {
  const hex = String(address || '').toLowerCase().replace(/[^0-9a-f]/g, '');
  if (hex.length < 6) return '';
  return hex.slice(-6).match(/../g).join(':');
}

// Whether what was typed names this tail. Colons, dashes, spaces and case do not matter.
export function tailMatches(typed, tail) {
  const want = String(tail || '').replace(/:/g, '');
  return want.length === 6 && String(typed || '').toLowerCase().replace(/[^0-9a-f]/g, '') === want;
}

// Boards the page has been told of: tail -> [kind, what its owner calls it]. Shown beside the tail; never
// trusted in place of it. Empty unless the folder carries a list of its own (bench_boards.json).
export const KNOWN = {};
export function know(table) {
  for (const [tail, row] of Object.entries(table || {}))
    if (/^([0-9a-f]{2}:){2}[0-9a-f]{2}$/.test(tail) && Array.isArray(row) && KIND_NAMES[row[0]] && typeof row[1] === 'string') KNOWN[tail] = [row[0], row[1].slice(0, 60)];
}
export const nameOf = tail => KNOWN[tail]?.[1] || 'a board this page does not know';

// Why this pack must not go on this board, or '' if nothing known stands against it.
export function kindProblem(kind, tail) {
  const known = KNOWN[tail];
  if (known && known[0] !== kind) return `This is the ${known[1]}; the pack is for a ${KIND_NAMES[kind]}. Nothing will be written.`;
  return '';
}

// The flash chip's size from its JEDEC ID (the capacity byte, as esptool-js reads it), or 0.
export function flashFromId(id) {
  const capacity = (id >>> 16) & 0xFF;
  if (capacity >= 0x12 && capacity <= 0x1C) return 2 ** capacity;
  if (capacity >= 0x20 && capacity <= 0x22) return 2 ** (capacity - 6);
  if (capacity >= 0x32 && capacity <= 0x3A) return 2 ** (capacity - 0x20);
  return 0;
}
export const describeFlashId = id => `maker 0x${(id & 0xFF).toString(16).padStart(2, '0')}, device 0x${((id >>> 8) & 0xFFFF).toString(16).padStart(4, '0')}`
  + (flashFromId(id) ? `, ${flashFromId(id) >> 20} MB by its own ID` : ', size not in its ID');

// Whether two partition tables list the same partitions. A board whose table
// differs is getting a different layout, which the page makes the owner tick.
export function sameTable(a, b) {
  const x = parseTable(a), y = parseTable(b);
  return !!x && !!y && JSON.stringify(x) === JSON.stringify(y);
}

// A saved first 64 KB is named for what it is and when, not for the board: the name is what shows in a folder
// or goes along when the file is passed on. Which board it came from is written inside it instead, in the
// file's first bytes. On the C5 nothing lives below the bootloader at 0x2000 and a restore writes nothing
// there, so those bytes are free to say it.
//
// Three bytes of an address do not say which board, and a name is whatever a file was renamed to. So the file
// also carries a check: SHA-256 over the board's whole address and every byte a restore writes. A restore
// works the check out again for the board on the cable; another board's file, or one changed since, does not
// pass. The whole address is not written in the file. It is not a secret kept
// from whoever holds the file either: the file is private for what its settings hold.
export const backupName = (kind, when) =>
  `lookout-${kind}-first64k-${when.toISOString().replace(/[-:]/g, '').slice(0, 15)}.bin`;
const SAVED_MARK = 'LOOKOUT-SAVED-64K board=';
export const wholeAddress = address => {
  const hex = String(address || '').toLowerCase().replace(/[^0-9a-f]/g, '');
  return hex.length === 12 || hex.length === 16 ? hex : '';
};
async function checkOf(saved, address) {
  const who = new TextEncoder().encode(`LOOKOUT-SAVED-64K\n${wholeAddress(address)}\n`);
  const all = new Uint8Array(who.length + SAVE_SIZE - BOOTLOADER_AT);
  all.set(who); all.set(saved.subarray(BOOTLOADER_AT, SAVE_SIZE), who.length);
  return [...new Uint8Array(await crypto.subtle.digest('SHA-256', all))].map(b => b.toString(16).padStart(2, '0')).join('');
}
export async function markSaved(saved, tail, address) {
  if (!(saved instanceof Uint8Array) || saved.length !== SAVE_SIZE || !/^([0-9a-f]{2}:){2}[0-9a-f]{2}$/.test(tail)
      || !wholeAddress(address) || tailOf(address) !== tail) throw Error('That is not a first 64 KB and its board.');
  const out = saved.slice();
  out.set(new TextEncoder().encode(`${SAVED_MARK}${tail} check=${await checkOf(saved, address)}\n`), 0);
  return out;
}
const savedHeader = saved => !(saved instanceof Uint8Array) || saved.length < 128 ? null
  : /^LOOKOUT-SAVED-64K board=((?:[0-9a-f]{2}:){2}[0-9a-f]{2})(?: check=([0-9a-f]{64}))?\n/.exec(new TextDecoder('latin1').decode(saved.subarray(0, 128)));
export function tailInSaved(saved) {
  const m = savedHeader(saved);
  return m ? m[1] : '';
}
// 'good': saved from this very board and not changed since. 'bad': it carries a check and this board and
// these bytes do not make it. 'none': it carries no check (saved before 2026-12-19); nothing can be said.
export async function savedCheck(saved, address) {
  const m = savedHeader(saved);
  if (!m || !m[2]) return 'none';
  if (saved.length !== SAVE_SIZE || !wholeAddress(address)) return 'bad';
  return m[2] === await checkOf(saved, address) ? 'good' : 'bad';
}
// Files saved before 2026-12-19 carry the board in their name; those are still read, unchecked.
export function tailInBackupName(name) {
  const m = /-([0-9a-f]{6})-first64k-/.exec(String(name || '').toLowerCase());
  return m ? m[1].match(/../g).join(':') : '';
}

// Which program slot the start-up choice points at, 0 or 1, or null for none
// (blank: the bootloader then runs the first slot). Each 32-byte otadata entry
// begins with a sequence number; the higher valid one wins, and (seq - 1) % 2
// is the slot. Entries of all 0xFF are blank.
export function chosenSlot(otadata) {
  if (!otadata || otadata.length < 0x1020) return null;
  const view = new DataView(otadata.buffer, otadata.byteOffset, otadata.byteLength);
  let best = 0;
  for (const at of [0, 0x1000]) {
    const seq = view.getUint32(at, true);
    if (seq !== 0xFFFFFFFF && seq > best) best = seq;
  }
  return best ? (best - 1) % 2 : null;
}

// What a program says of itself: whose it is, for which board, from which build. null without exactly one mark.
export function imageMark(data) {
  const text = new TextDecoder('latin1').decode(data), found = new Set();
  for (const m of text.matchAll(/(LOOKOUT|SKINWALKER)-IMAGE kind=([a-z-]{1,20}) build=([0-9A-Za-z.+-]{1,40})\0/g)) found.add(m.slice(1).join(' '));
  if (found.size !== 1) return null;
  const [product, kind, build] = [...found][0].split(' ');
  return { product, kind, build };
}
// What a node's program says of itself besides: its build number, and which board it is for. null without
// exactly one such mark; a handheld's program carries none.
export function nodeMark(data) {
  const text = new TextDecoder('latin1').decode(data), found = new Set();
  for (const m of text.matchAll(/LOOKOUT-NODE-IMAGE build=(\d{1,5}) board=(\d{1,3})\0/g)) found.add(m[1] + ' ' + m[2]);
  if (found.size !== 1) return found.size ? null : undefined;
  const [build, board] = [...found][0].split(' ').map(Number);
  return { build, board };
}
// Why this program is not the one the plan describes, or ''. The layouts of the handheld and the nodes
// are the same in another product of the same boards, so the table alone cannot tell.
export function markProblem(plan, data) {
  const mark = imageMark(data);
  if (!mark) return 'its program does not say what it is';
  if (mark.product !== 'LOOKOUT') return `its program is ${mark.product[0] + mark.product.slice(1).toLowerCase()}'s, not Lookout's`;
  if (mark.kind !== plan.kind) return `its program is for the ${mark.kind}, not the ${plan.kind}`;
  if (mark.build.endsWith('+') || !mark.build.endsWith('-' + plan.commit.slice(0, 7).toUpperCase()))
    return `its program is build ${mark.build}, not the commit the pack names (${plan.commit.slice(0, 7)})`;
  // A node's program also carries its build number and its board. The plan says both, and used to be taken at
  // its word: the program's own is what goes on the board and what a node
  // compares when it is offered an update, so the two have to agree.
  const node = nodeMark(data);
  if (plan.kind in NODE_BOARD) {
    if (!node) return 'its program does not say which node build and board it is';
    if (node.board !== NODE_BOARD[plan.kind]) return `its program is marked for node board ${node.board}, not this pack's (${NODE_BOARD[plan.kind]})`;
    if (node.build !== plan.nodeBuild) return `its program is node build ${node.build}, not the ${plan.nodeBuild} the pack names`;
  } else if (node !== undefined) return 'its program is marked as a node\'s';
  return '';
}

// A pack's plan from the site, checked before anything is trusted: four pieces
// (bootloader, table, a blank start-up choice, the program) at the addresses
// its own table says, nothing below 0x2000, nothing overlapping, nothing into
// the saved settings.
export function validatePlan(plan) {
  const bad = why => { throw Error('This pack is not usable: ' + why); };
  if (!plan || plan.chip !== 'esp32c5' || !KINDS.includes(plan.kind) || !Array.isArray(plan.parts) || plan.parts.length !== 4) bad('wrong shape');
  if (!/^[0-9a-f]{7,40}$/.test(plan.commit || '')) bad('no commit');
  if (plan.flashBytes !== LAYOUT_BYTES[plan.kind]) bad('no flash size, or not that board\'s');
  if (plan.kind in NODE_BOARD && (plan.nodeBoard !== NODE_BOARD[plan.kind] || !Number.isInteger(plan.nodeBuild))) bad('its image is marked for another board');
  const want = [['bootloader.bin', BOOTLOADER_AT, 0x6000], ['partitions.bin', TABLE_AT, 0x1000], ['otadata.bin', null, 0x2000], ['firmware.bin', null, null]];
  plan.parts.forEach((p, i) => {
    if (p.file !== want[i][0]) bad('unexpected file ' + p.file);
    if (!Number.isInteger(p.offset) || !Number.isInteger(p.bytes) || p.bytes <= 0 || p.bytes % 4) bad('bad size for ' + p.file);
    if (want[i][1] !== null && p.offset !== want[i][1]) bad(p.file + ' is aimed at the wrong address');
    if (want[i][2] !== null && p.bytes > want[i][2]) bad(p.file + ' is too large');
    if (!/^[a-f0-9]{64}$/.test(p.sha256) || !/^[a-f0-9]{32}$/.test(p.md5)) bad('bad checksum for ' + p.file);
    if (p.offset + p.bytes > plan.flashBytes) bad(p.file + ' runs past the end of the flash');
  });
  const sorted = [...plan.parts].sort((a, b) => a.offset - b.offset);
  for (let i = 1; i < sorted.length; i++)
    if (sorted[i - 1].offset + sorted[i - 1].bytes > sorted[i].offset) bad('pieces overlap');
  if (sorted[0].offset < BOOTLOADER_AT) bad('a piece is aimed below the bootloader');
  const nvs = plan.nvs;
  if (nvs) for (const p of plan.parts)
    if (p.offset < nvs.offset + nvs.size && nvs.offset < p.offset + p.bytes) bad(p.file + ' would overwrite the saved settings');
  return plan;
}

// The layouts this page may write, by what the pack is for: label, type, subtype, offset, size. A pack
// whose own table is anything else is not written, whatever its plan says of itself.
const HANDHELD_LAYOUT = [['nvs', 1, 2, 0x9000, 0x5000], ['otadata', 1, 0, 0xE000, 0x2000], ['app0', 0, 16, 0x10000, 0x600000],
  ['app1', 0, 17, 0x610000, 0x600000], ['coredump', 1, 3, 0xC10000, 0x10000]];
const NODE_LAYOUT = [['nvs', 1, 2, 0x9000, 0x5000], ['otadata', 1, 0, 0xE000, 0x2000], ['app0', 0, 16, 0x10000, 0x330000],
  ['app1', 0, 17, 0x340000, 0x330000], ['spiffs', 1, 130, 0x670000, 0x180000], ['coredump', 1, 3, 0x7F0000, 0x10000]];
export const LAYOUTS = { handheld: HANDHELD_LAYOUT, xiao: NODE_LAYOUT, tdongle: NODE_LAYOUT };
export const LAYOUT_BYTES = { handheld: 16 << 20, xiao: 8 << 20, tdongle: 8 << 20 };
const layoutOf = raw => (parseTable(raw) || []).map(p => [p.label, p.type, p.subtype, p.offset, p.size]);
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
// What a table on a board is laid out for: 'handheld', 'node', or '' for anything else (or nothing).
export const layoutFamily = raw => same(layoutOf(raw), HANDHELD_LAYOUT) ? 'handheld' : same(layoutOf(raw), NODE_LAYOUT) ? 'node' : '';

// A pack's pieces as fetched, against the pack's own partition table: the layout is the one this page
// knows for that board, each piece goes exactly where that table puts it, and the saved settings are
// the table's, not the plan's word for them. Run after the pieces' hashes have been checked.
export function checkPieces(plan) {
  const bad = why => { throw Error('This pack is not usable: ' + why); };
  const [bootloader, tablePiece, choice, program] = plan.parts;
  if (plan.parts.some(p => !(p.data instanceof Uint8Array) || p.data.length !== p.bytes)) bad('a piece is missing');
  if (plan.flashBytes !== LAYOUT_BYTES[plan.kind]) bad('it does not name that board\'s flash size');
  if (!same(layoutOf(tablePiece.data), LAYOUTS[plan.kind])) bad('its partition table is not the layout this page knows for that board');
  const table = parseTable(tablePiece.data);
  if (table.some(p => p.offset + p.size > plan.flashBytes)) bad('its table runs past the end of the flash');
  const otadata = table.find(p => p.type === 1 && p.subtype === 0), nvs = table.find(p => p.type === 1 && p.subtype === 2);
  const first = appsIn(table).sort((a, b) => a.offset - b.offset)[0];
  if (choice.offset !== otadata.offset || choice.bytes !== otadata.size) bad('the start-up choice is not aimed where its table has it');
  if (choice.data.some(b => b !== 0xFF)) bad('the start-up choice is not blank');
  if (program.offset !== first.offset || program.bytes > first.size) bad('the program is not aimed at its table\'s first slot, or does not fit it');
  if (bootloader.data[0] !== IMAGE_MAGIC || program.data[0] !== IMAGE_MAGIC) bad('a piece is not what its name says');
  const mark = markProblem(plan, program.data);
  if (mark) bad(mark);
  for (const p of plan.parts)
    if (p.offset < nvs.offset + nvs.size && nvs.offset < p.offset + p.bytes) bad(p.file + ' would overwrite the saved settings');
  plan.nvs = { offset: nvs.offset, size: nvs.size };
  return plan;
}

// Why this pack must not go on a board with this much flash, or ''. XIAO nodes have 8 MB.
// A T-Dongle node can report 16 MB while using the same 8 MB partition layout.
// The chip cannot identify the board, so the owner still confirms its type.
export function flashProblem(plan, flashBytes) {
  if (!flashBytes) return 'The size of this board\'s flash could not be read. Nothing will be written.';
  if (flashBytes < plan.flashBytes) return `This board's flash (${flashBytes >> 20} MB) is smaller than the pack needs (${plan.flashBytes >> 20} MB).`;
  if (plan.kind === 'xiao' && flashBytes !== plan.flashBytes)
    return `This board's flash is ${flashBytes >> 20} MB. A XIAO node has ${plan.flashBytes >> 20} MB: this is not a node.`;
  if (plan.kind === 'tdongle' && flashBytes !== plan.flashBytes && flashBytes !== (16 << 20))
    return `This board's flash is ${flashBytes >> 20} MB. A T-Dongle node uses 8 or 16 MB: this is not a node.`;
  return '';
}

// How old a pack may be, in a folder still being worked on, before the page says so beside Write. A
// warning stops nothing. A released folder does not age: its pack is the release.
export const STALE_AFTER_HOURS = 12;
function span(seconds) {
  const minutes = Math.floor(seconds / 60), hours = Math.floor(minutes / 60), days = Math.floor(hours / 24);
  const of = (n, word) => `${n} ${word}${n === 1 ? '' : 's'}`;
  return days >= 2 ? of(days, 'day') : hours >= 1 ? of(hours, 'hour') : of(Math.max(minutes, 0), 'minute');
}
// What the page shows of a pack beside Write: its commit, when it was put together, and a
// warning when that is long ago, in the future, or not told (a pack from before plans said).
export function packFacts(plan, nowMs, bench = false) {
  if (!plan) return { commit: '', when: '', warning: '' };
  const commit = /^[0-9a-f]{7,40}$/.test(plan.commit || '') ? plan.commit.slice(0, 7) : '';
  const at = plan.assembledAt, again = bench ? 'Run assemble.py again before writing.' : 'Get the flasher again from the release.';
  if (!Number.isInteger(at) || at <= 0)
    return { commit, when: 'put together: not told', warning: `This pack does not say when it was put together${commit ? '' : ' or from which commit'}. It may be an old one. ${again}` };
  const age = Math.floor(nowMs / 1000) - at;
  const when = `put together ${new Date(at * 1000).toISOString().slice(0, 16).replace('T', ' ')} UTC` + (age >= 0 ? `, ${span(age)} ago` : '');
  let warning = '';
  if (!commit) warning = `This pack does not name its commit. ${again}`;
  else if (bench && age < -300) warning = `This pack says it was put together in the future. Check this computer's clock. ${again}`;
  else if (bench && age > STALE_AFTER_HOURS * 3600) warning = `This pack is ${span(age)} old. Nothing committed since is in it. ${again}`;
  return { commit, when, warning };
}
// Everything a plan says that decides what is written and where, as one line to compare.
export const planLine = p => JSON.stringify([p.chip, p.kind, p.commit, p.assembledAt ?? null, p.flashBytes, p.nodeBoard ?? null, p.nodeBuild ?? null,
  (Array.isArray(p.parts) ? p.parts : []).map(x => [x.file, x.offset, x.bytes, x.sha256, x.md5])]);
// Whether the folder now serves another pack than the one this page loaded: '' or what to say. The plan
// served is checked as a plan before it is compared, and all of it is compared: the commit, the time and the
// pieces' SHA-256 alone left the addresses, sizes, MD5s and the node's marks to differ unseen.
export function packChanged(loaded, served) {
  if (!loaded) return '';
  // Not being able to ask is not an answer: nothing is written on an unanswered question.
  if (!served) return 'The folder could not be asked whether it still holds this pack. Check the connection to the page and try again.';
  let usable = true;
  try { validatePlan(served); } catch { usable = false; }
  if (usable && planLine(loaded) === planLine(served)) return '';
  return `The folder now holds another pack (${String(served.commit || 'no commit').slice(0, 7)}) than the one this page loaded (${String(loaded.commit || '').slice(0, 7)}). Reload the page before writing.`;
}

// The pieces of a restore from a saved first 64 KB: everything from the
// bootloader up (the C5 keeps nothing it needs below 0x2000), as one piece.
export function restorePiece(saved) {
  if (!(saved instanceof Uint8Array) || saved.length !== SAVE_SIZE) throw Error('That file is not a saved first 64 KB.');
  if (saved[BOOTLOADER_AT] !== IMAGE_MAGIC || !parseTable(saved.subarray(TABLE_AT, TABLE_AT + TABLE_SIZE)))
    throw Error('That file holds no bootloader and table. Nothing was written.');
  return { file: 'saved first 64 KB', offset: BOOTLOADER_AT, data: saved.slice(BOOTLOADER_AT), bytes: SAVE_SIZE - BOOTLOADER_AT };
}

// Read `length` bytes of flash from `address` in 64-byte blocks, or null if it
// cannot be done. `readBlock(at)` gives the 64 bytes at `at` or throws.
// On the C5 the ROM's reply to one particular block can stall and the chip then
// stops answering (the BSP measured it at 0x9580 on a 3.5-inch board). A block
// that fails is read again as the halves of two blocks either side, after
// `revive()` has reached the chip again.
export async function readInBlocks(readBlock, revive, address, length, progress) {
  const BLOCK = 64, out = new Uint8Array(length);
  const first = address - (address % BLOCK);
  const tryBlock = async at => { try { const b = await readBlock(at); return b instanceof Uint8Array && b.length >= BLOCK ? b : null; } catch { return null; } };
  for (let at = first; at < address + length; at += BLOCK) {
    let block = await tryBlock(at);
    for (const shift of [32, 16, 8]) {
      if (block) break;
      if (at < shift) return null;
      await revive();
      const before = await tryBlock(at - shift);
      const after = before && await tryBlock(at - shift + BLOCK);
      if (before && after) { block = new Uint8Array(BLOCK); block.set(before.subarray(shift)); block.set(after.subarray(0, shift), BLOCK - shift); }
    }
    if (!block) return null;
    const from = Math.max(at, address), to = Math.min(at + BLOCK, address + length);
    out.set(block.subarray(from - at, to - at), from - address);
    if (progress) progress(to - address, length);
  }
  return out;
}

// Which port to try next: the one that was chosen, while the browser still shows it, and no other.
// A port cannot say which board it is, so once the chosen one is gone it has to be chosen again.
export function nextPort(chosen, now) {
  return now.includes(chosen) ? chosen : null;
}
