// SPDX-License-Identifier: MIT
// Host tests for the flasher's decisions. Run: node --test web/flasher/test/
import test from 'node:test';
import assert from 'node:assert/strict';
import { createHash, webcrypto } from 'node:crypto';
import { readFileSync } from 'node:fs';
import * as F from '../flasher.mjs';
import { md5 } from '../md5.mjs';

// Node 18 provides Web Crypto through node:crypto without a browser global.
globalThis.crypto ??= webcrypto;

test('the address end has a visible place before connecting', () => {
  const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
  assert.match(html, /<p[^>]*>ADDRESS END<\/p>\s*<p id="tail">CONNECT FIRST<\/p>/);
});

function entry(label, type, subtype, offset, size) {
  const raw = new Uint8Array(32), view = new DataView(raw.buffer);
  raw[0] = 0xAA; raw[1] = 0x50; raw[2] = type; raw[3] = subtype;
  view.setUint32(4, offset, true); view.setUint32(8, size, true);
  raw.set(new TextEncoder().encode(label), 12);
  return raw;
}
function join(...pieces) {
  const out = new Uint8Array(pieces.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of pieces) { out.set(p, at); at += p.length; }
  return out;
}
const blank = n => new Uint8Array(n).fill(0xFF);
const table = () => join(entry('nvs', 1, 2, 0x9000, 0x5000), entry('otadata', 1, 0, 0xE000, 0x2000),
  entry('app0', 0, 0x10, 0x10000, 0x600000), entry('app1', 0, 0x11, 0x610000, 0x600000), Uint8Array.of(0xEB, 0xEB), blank(94));
const H = 'a'.repeat(64), M = 'b'.repeat(32);
const goodPlan = () => ({ chip: 'esp32c5', kind: 'handheld', commit: '98bf8d6', flashBytes: 16 << 20, nvs: { offset: 0x9000, size: 0x5000 },
  parts: [{ file: 'bootloader.bin', offset: 0x2000, bytes: 20752, sha256: H, md5: M },
    { file: 'partitions.bin', offset: 0x8000, bytes: 3072, sha256: H, md5: M },
    { file: 'otadata.bin', offset: 0xE000, bytes: 0x2000, sha256: H, md5: M },
    { file: 'firmware.bin', offset: 0x10000, bytes: 2852832, sha256: H, md5: M }] });

test('a table is read until its end', () => {
  const parts = F.parseTable(table());
  assert.deepEqual(parts.map(p => p.label), ['nvs', 'otadata', 'app0', 'app1']);
  assert.equal(F.findPart(parts, 'otadata').offset, 0xE000);
  assert.equal(F.parseTable(blank(0xC00)), null);
});

test('the tail is the last three bytes, however the address is written', () => {
  // Made-up addresses: no board's whole address belongs in this repository.
  assert.equal(F.tailOf('02:00:00:aa:bb:cc'), 'aa:bb:cc');
  assert.equal(F.tailOf('020000DDEEFF'), 'dd:ee:ff');
  assert.equal(F.tailOf(''), '');
  // The page knows no board until it is told of some, and a release is told of none.
  assert.equal(F.nameOf('aa:bb:cc'), 'a board this page does not know');
  assert.equal(F.kindProblem('xiao', 'aa:bb:cc'), '');
  F.know({ 'aa:bb:cc': ['handheld', 'desk handheld'], 'dd:ee:ff': ['tdongle', 'the T-Dongle node'],
    'not a tail': ['handheld', 'x'], '11:22:33': ['toaster', 'x'], '44:55:66': 'x' });
  assert.equal(F.nameOf('aa:bb:cc'), 'desk handheld');
  assert.equal(F.nameOf('dd:ee:ff'), 'the T-Dongle node');
  assert.equal(F.nameOf('00:00:01'), 'a board this page does not know');
  assert.deepEqual(Object.keys(F.KNOWN).sort(), ['aa:bb:cc', 'dd:ee:ff']);
});

test('a typed tail must name this board exactly', () => {
  assert.ok(F.tailMatches('aa:bb:cc', 'aa:bb:cc'));
  assert.ok(F.tailMatches(' AA-BB-CC ', 'aa:bb:cc'));
  assert.ok(!F.tailMatches('aa:bb:c', 'aa:bb:cc'));
  assert.ok(!F.tailMatches('dd:ee:ff', 'aa:bb:cc'));
  assert.ok(!F.tailMatches('', ''));
});

test('a backup is not named for its board; the board is written inside it, and a restore reads it back', async () => {
  const name = F.backupName('handheld', new Date('2026-12-12T07:08:09Z'));
  assert.equal(name, 'lookout-handheld-first64k-20261212T070809.bin');
  assert.equal(F.tailInBackupName(name), '');
  const read = new Uint8Array(F.SAVE_SIZE).fill(0xFF);
  read[F.BOOTLOADER_AT] = 0xE9; read[0x9000] = 0x5A;
  const whole = '02:20:30:aa:bb:cc';
  const saved = await F.markSaved(read, 'aa:bb:cc', whole);
  assert.equal(F.tailInSaved(saved), 'aa:bb:cc');
  // The check inside it: this board and these bytes pass; no other board does, though its address ends the
  // same, and no changed file does, in the settings or anywhere else a restore writes.
  assert.equal(await F.savedCheck(saved, whole), 'good');
  assert.equal(await F.savedCheck(saved, '02:20:30:AA:BB:CC'), 'good');
  assert.equal(await F.savedCheck(saved, '06:20:30:aa:bb:cc'), 'bad');
  assert.equal(await F.savedCheck(saved, ''), 'bad');
  for (const at of [F.BOOTLOADER_AT, 0x8000, 0x9000, 0xe000, F.SAVE_SIZE - 1]) {
    const changed = saved.slice(); changed[at] ^= 1;
    assert.equal(await F.savedCheck(changed, whole), 'bad', `a change at 0x${at.toString(16)}`);
  }
  // The whole address is not in the file.
  const text = new TextDecoder('latin1').decode(saved.subarray(0, F.BOOTLOADER_AT));
  assert.ok(!text.includes('02:20:30') && !text.includes('022030'));
  // A file from the page before this one names its board and carries no check: nothing can be said of it.
  const older = read.slice(); older.set(new TextEncoder().encode('LOOKOUT-SAVED-64K board=aa:bb:cc\n'), 0);
  assert.equal(F.tailInSaved(older), 'aa:bb:cc');
  assert.equal(await F.savedCheck(older, whole), 'none');
  assert.equal(await F.savedCheck(read, whole), 'none');
  assert.equal(F.tailInSaved(read), '');
  // Only bytes below the bootloader are used for it: all that a restore writes is as it was read.
  assert.deepEqual(saved.subarray(F.BOOTLOADER_AT), read.subarray(F.BOOTLOADER_AT));
  assert.equal(read[0], 0xFF);
  await assert.rejects(F.markSaved(read.subarray(1), 'aa:bb:cc', whole), /not a first 64 KB/);
  await assert.rejects(F.markSaved(read, 'aa:bb:cc:dd', whole), /not a first 64 KB/);
  await assert.rejects(F.markSaved(read, 'aa:bb:cc', '02:20:30:aa:bb:dd'), /not a first 64 KB/);
  await assert.rejects(F.markSaved(read, 'aa:bb:cc', 'aa:bb:cc'), /not a first 64 KB/);
  // A file saved by an earlier page carries the board in its name, and is still read.
  assert.equal(F.tailInBackupName('lookout-handheld-aabbcc-first64k-20261212T070809 (1).bin'), 'aa:bb:cc');
  assert.equal(F.tailInBackupName('something.bin'), '');
});

test('the start-up choice: blank, slot 0, slot 1', () => {
  const ota = blank(0x2000), view = new DataView(ota.buffer);
  assert.equal(F.chosenSlot(ota), null);
  view.setUint32(0, 1, true); assert.equal(F.chosenSlot(ota), 0);
  view.setUint32(0x1000, 2, true); assert.equal(F.chosenSlot(ota), 1);
  assert.equal(F.chosenSlot(null), null);
});

test('a good plan is accepted', () => { assert.ok(F.validatePlan(goodPlan())); });

test('a bad plan is refused', () => {
  const refuse = (change, why) => { const p = goodPlan(); change(p); assert.throws(() => F.validatePlan(p), why); };
  refuse(p => { p.kind = 'node'; }, /wrong shape/);
  refuse(p => { p.chip = 'esp32s3'; }, /wrong shape/);
  refuse(p => { p.commit = ''; }, /no commit/);
  refuse(p => { p.parts[0].offset = 0; }, /wrong address/);
  refuse(p => { p.parts[2].offset = 0x9000; }, /overlap|saved settings/);
  refuse(p => { p.parts[2].offset = 0xA000; p.parts[2].bytes = 0x1000; }, /saved settings/);
  refuse(p => { p.parts[3].offset = 0x0; }, /overlap|below/);
  refuse(p => { p.parts[3].offset = (16 << 20) - 0x1000; }, /past the end/);
  refuse(p => { p.parts[1].md5 = 'x'; }, /checksum/);
  refuse(p => { p.parts.pop(); }, /wrong shape/);
});

test('a restore takes a whole saved 64 KB with a bootloader and table, from 0x2000', () => {
  const saved = blank(0x10000);
  assert.throws(() => F.restorePiece(saved), /no bootloader/);
  saved[0x2000] = 0xE9; saved.set(table(), 0x8000);
  const piece = F.restorePiece(saved);
  assert.equal(piece.offset, 0x2000);
  assert.equal(piece.bytes, 0xE000);
  assert.equal(piece.data[0], 0xE9);
  assert.throws(() => F.restorePiece(blank(100)), /not a saved/);
});

test('md5 agrees with node\'s', () => {
  for (const n of [0, 1, 55, 56, 63, 64, 65, 0xE000]) {
    const data = Uint8Array.from({ length: n }, (_, i) => (i * 31 + 7) & 0xFF);
    assert.equal(md5(data), createHash('md5').update(data).digest('hex'), `length ${n}`);
  }
});

test('reading goes around a block that stalls the chip', async () => {
  const flash = Uint8Array.from({ length: 0x400 }, (_, i) => i & 0xFF);
  let revived = 0;
  const read = async at => { if (at === 0x180) throw Error('stall'); return flash.slice(at, at + 64); };
  const got = await F.readInBlocks(read, async () => { revived++; }, 0x100, 0x200);
  assert.deepEqual(got, flash.slice(0x100, 0x300));
  assert.equal(revived, 1);
});

test('a pack for another kind of board is refused on a board the page knows', () => {
  F.know({ 'aa:bb:cc': ['handheld', 'desk handheld'], 'dd:ee:ff': ['tdongle', 'the T-Dongle node'] });
  assert.equal(F.kindProblem('handheld', 'aa:bb:cc'), '');
  assert.match(F.kindProblem('xiao', 'aa:bb:cc'), /desk handheld/);
  assert.match(F.kindProblem('xiao', 'dd:ee:ff'), /T-Dongle/);
  assert.equal(F.kindProblem('tdongle', 'dd:ee:ff'), '');
  assert.equal(F.kindProblem('xiao', '01:02:03'), '');
});

test('the flash size from the chip\'s own ID', () => {
  assert.equal(F.flashFromId(0x1940C8), 32 << 20);   // capacity byte 0x19: what a 32 MB 3.5" handheld reported
  assert.equal(F.flashFromId(0x1740EF), 8 << 20);
  assert.equal(F.flashFromId(0x18_0000), 16 << 20);
  assert.equal(F.flashFromId(0x20_0000), 64 << 20);
  assert.equal(F.flashFromId(0x39_0000), 32 << 20);
  assert.equal(F.flashFromId(0xFF_FFFF), 0);
  assert.match(F.describeFlashId(0x1940C8), /maker 0xc8, device 0x1940, 32 MB/);
});

test('two tables are the same only when every partition is', () => {
  const other = join(entry('nvs', 1, 2, 0x9000, 0x5000), entry('otadata', 1, 0, 0xE000, 0x2000),
    entry('app0', 0, 0x10, 0x10000, 0x330000), Uint8Array.of(0xEB, 0xEB), blank(94));
  assert.ok(F.sameTable(table(), table()));
  assert.ok(!F.sameTable(table(), other));
  assert.ok(!F.sameTable(blank(0xC00), table()));
});

test('a node plan must carry its own board\'s mark', () => {
  const node = () => ({ ...goodPlan(), kind: 'xiao', flashBytes: 8 << 20, nodeBuild: 12, nodeBoard: 1 });
  assert.ok(F.validatePlan(node()));
  assert.throws(() => F.validatePlan({ ...node(), nodeBoard: 2 }), /another board/);
  assert.throws(() => F.validatePlan({ ...node(), nodeBuild: undefined }), /another board/);
  assert.throws(() => F.validatePlan({ ...node(), kind: 'tdongle' }), /another board/);
  assert.ok(F.validatePlan({ ...node(), kind: 'tdongle', nodeBoard: 2 }));
});

test('a pack says its commit and age beside Write, and an old or undated one is warned of', () => {
  const made = Date.UTC(2026, 11, 12, 6, 49) / 1000, at = hours => (made + hours * 3600) * 1000;
  const plan = { ...goodPlan(), assembledAt: made };
  assert.deepEqual(F.packFacts(plan, at(1)), { commit: '98bf8d6', when: 'put together 2026-12-12 06:49 UTC, 1 hour ago', warning: '' });
  assert.equal(F.packFacts(plan, at(F.STALE_AFTER_HOURS), true).warning, '');
  const late = F.packFacts(plan, at(20), true);                      // The pack that went on a board a day late.
  assert.match(late.when, /20 hours ago/);
  assert.match(late.warning, /20 hours old.*assemble\.py again/);
  assert.match(F.packFacts(plan, at(72), true).warning, /3 days old/);
  // A released folder does not age, and a visitor is never sent to a script they do not have.
  assert.equal(F.packFacts(plan, at(13)).warning, '');
  assert.equal(F.packFacts(plan, at(24 * 400)).warning, '');
  assert.equal(F.packFacts(plan, at(-1)).warning, '');
  assert.doesNotMatch(F.packFacts({ ...goodPlan(), commit: '' }, at(0)).warning, /assemble/);
  assert.match(F.packFacts(plan, at(0) + 5000).when, /0 minutes ago/);
  // A pack from before plans said when: the page cannot call it new.
  const undated = F.packFacts(goodPlan(), at(0));
  assert.equal(undated.commit, '98bf8d6');
  assert.match(undated.warning, /does not say when/);
  for (const wrong of ['yesterday', 0, -5, 1.5, null]) assert.match(F.packFacts({ ...goodPlan(), assembledAt: wrong }, at(0)).warning, /does not say when/);
  const nameless = F.packFacts({ ...goodPlan(), commit: '' }, at(0));
  assert.equal(nameless.commit, '');
  assert.match(nameless.warning, /or from which commit/);
  assert.match(F.packFacts({ ...plan, commit: undefined }, at(1)).warning, /does not name its commit/);
  assert.match(F.packFacts(plan, at(-1), true).warning, /in the future/);
  assert.equal(F.packFacts(plan, at(0) - 60000, true).warning, '');   // A minute of clock slack is not the future.
  assert.deepEqual(F.packFacts(null, at(0)), { commit: '', when: '', warning: '' });
  assert.ok(F.validatePlan(plan));                             // The time changes nothing about what is accepted.
});

test('a folder assembled again under an open page is told', () => {
  const made = 1797058140, loaded = { ...goodPlan(), assembledAt: made };
  assert.equal(F.packChanged(loaded, { ...goodPlan(), assembledAt: made }), '');
  assert.match(F.packChanged(loaded, { ...goodPlan(), commit: '4b2eb86', assembledAt: made + 9 }), /another pack \(4b2eb86\).*loaded \(98bf8d6\).*Reload/);
  assert.notEqual(F.packChanged(loaded, { ...goodPlan(), assembledAt: made + 9 }), '');
  const other = { ...goodPlan(), assembledAt: made };
  other.parts[3] = { ...other.parts[3], sha256: 'c'.repeat(64) };
  assert.notEqual(F.packChanged(loaded, other), '');
  assert.equal(F.packChanged(null, loaded), '');
  assert.match(F.packChanged(loaded, null), /could not be asked/);          // No answer is not a yes.
  assert.notEqual(F.packChanged(loaded, {}), '');
  // All of the plan is compared, not only the commit, the time and the SHA-256s: an address, a size, an MD5
  // or a flash size that differs is another pack. So is a served plan that is not a usable plan at all.
  const changed = edit => { const p = { ...goodPlan(), assembledAt: made }; p.parts = p.parts.map(x => ({ ...x })); edit(p); return F.packChanged(loaded, p); };
  assert.equal(changed(() => {}), '');
  assert.notEqual(changed(p => { p.parts[3].md5 = 'd'.repeat(32); }), '');
  assert.notEqual(changed(p => { p.parts[3].bytes += 4; }), '');
  assert.notEqual(changed(p => { p.parts[2].offset = 0xF000; }), '');
  assert.notEqual(changed(p => { p.parts[0].file = 'boot.bin'; }), '');
  assert.notEqual(changed(p => { p.chip = 'esp32c6'; }), '');
  assert.notEqual(changed(p => { p.flashBytes = 8 << 20; }), '');
  const node = () => ({ ...goodPlan(), kind: 'xiao', flashBytes: 8 << 20, nodeBuild: 12, nodeBoard: 1, assembledAt: made });
  assert.equal(F.packChanged(node(), node()), '');
  assert.notEqual(F.packChanged(node(), { ...node(), nodeBuild: 13 }), '');
  assert.notEqual(F.packChanged(node(), { ...node(), kind: 'tdongle', nodeBoard: 2 }), '');
  // The data the page fetched into its own copy is not part of the comparison.
  const held = { ...goodPlan(), assembledAt: made }; held.parts = held.parts.map(x => ({ ...x, data: new Uint8Array(4) })); held.nvs = { offset: 0x9000, size: 0x5000 };
  assert.equal(F.packChanged(held, { ...goodPlan(), assembledAt: made }), '');
});

test('a node pack\'s program must carry the node build and board its plan names', () => {
  const plan = { kind: 'xiao', commit: '98bf8d6', nodeBuild: 18, nodeBoard: 1 };
  const image = (...marks) => { const raw = new Uint8Array(4096); let at = 64; for (const m of marks) { raw.set(new TextEncoder().encode(m + '\0'), at); at += 200; } return raw; };
  const own = 'LOOKOUT-IMAGE kind=xiao build=0.1.0-98BF8D6';
  assert.deepEqual(F.nodeMark(image(own, 'LOOKOUT-NODE-IMAGE build=18 board=1')), { build: 18, board: 1 });
  assert.equal(F.markProblem(plan, image(own, 'LOOKOUT-NODE-IMAGE build=18 board=1')), '');
  assert.match(F.markProblem(plan, image(own)), /does not say which node build and board/);
  assert.match(F.markProblem(plan, image(own, 'LOOKOUT-NODE-IMAGE build=17 board=1')), /node build 17, not the 18/);
  assert.match(F.markProblem(plan, image(own, 'LOOKOUT-NODE-IMAGE build=18 board=2')), /marked for node board 2, not this pack's \(1\)/);
  assert.match(F.markProblem(plan, image(own, 'LOOKOUT-NODE-IMAGE build=18 board=1', 'LOOKOUT-NODE-IMAGE build=17 board=1')), /does not say which node build/);
  // The other node board, by its own number; and a handheld's program carries no node mark at all.
  const dongle = { kind: 'tdongle', commit: '98bf8d6', nodeBuild: 18, nodeBoard: 2 };
  assert.equal(F.markProblem(dongle, image('LOOKOUT-IMAGE kind=tdongle build=0.1.0-98BF8D6', 'LOOKOUT-NODE-IMAGE build=18 board=2')), '');
  assert.match(F.markProblem(dongle, image('LOOKOUT-IMAGE kind=tdongle build=0.1.0-98BF8D6', 'LOOKOUT-NODE-IMAGE build=18 board=1')), /node board 1/);
  const hand = { kind: 'handheld', commit: '98bf8d6' };
  assert.equal(F.markProblem(hand, image('LOOKOUT-IMAGE kind=handheld build=0.1.0-98BF8D6')), '');
  assert.match(F.markProblem(hand, image('LOOKOUT-IMAGE kind=handheld build=0.1.0-98BF8D6', 'LOOKOUT-NODE-IMAGE build=18 board=1')), /marked as a node's/);
});

// The pieces of a handheld pack as fetched: the page's own layout, a blank start-up choice, two images.
const layout = () => join(entry('nvs', 1, 2, 0x9000, 0x5000), entry('otadata', 1, 0, 0xE000, 0x2000),
  entry('app0', 0, 0x10, 0x10000, 0x600000), entry('app1', 0, 0x11, 0x610000, 0x600000), entry('coredump', 1, 3, 0xC10000, 0x10000),
  Uint8Array.of(0xEB, 0xEB), blank(3072 - 5 * 32 - 2));
const fetched = () => {
  const plan = goodPlan(), image = n => { const raw = new Uint8Array(n); raw[0] = F.IMAGE_MAGIC; return raw; };
  plan.parts[0].data = image(20752); plan.parts[1].data = layout(); plan.parts[2].data = blank(0x2000); plan.parts[3].data = image(2852832);
  marked(plan.parts[3].data, 'LOOKOUT-IMAGE kind=handheld build=0.1.0-98BF8D6');
  return plan;
};
// A program's own word for what it is, as the firmware carries it: the text and a zero byte.
function marked(data, text, at = 64) { data.fill(0, at, at + 80); data.set(new TextEncoder().encode(text + '\0'), at); return data; }

test('a fetched pack is checked against its own table, not its plan\'s word', () => {
  assert.ok(F.checkPieces(fetched()));
  const refuse = (change, why) => { const p = fetched(); change(p); assert.throws(() => F.checkPieces(p), why); };
  refuse(p => { p.parts[1].data = join(table(), blank(3072 - table().length)); }, /not the layout this page knows/);            // No coredump: another layout.
  refuse(p => { p.kind = 'xiao'; p.flashBytes = 8 << 20; }, /not the layout this page knows/);  // A 3.5" handheld's table in a node pack.
  refuse(p => { p.flashBytes = 32 << 20; }, /flash size/);
  refuse(p => { p.parts[2].offset = 0xF000; p.parts[2].bytes = 0x1000; p.parts[2].data = blank(0x1000); }, /start-up choice is not aimed/);
  refuse(p => { p.parts[2].data[9] = 0; }, /not blank/);
  refuse(p => { p.parts[3].offset = 0x610000; }, /first slot/);
  refuse(p => { p.parts[3].bytes = 0x600004; p.parts[3].data = new Uint8Array(0x600004); }, /first slot/);
  refuse(p => { p.parts[3].data[0] = 0; }, /not what its name says/);
  refuse(p => { p.parts[0].data = null; }, /missing/);
  // The program says whose it is, for which board, from which build. Another product of the same boards has
  // the same layouts, so the table alone would let its program through.
  refuse(p => { marked(p.parts[3].data, 'SKINWALKER-IMAGE kind=skinwalker build=98BF8D6'); }, /Skinwalker's, not Lookout's/);
  refuse(p => { marked(p.parts[3].data, 'LOOKOUT-IMAGE kind=xiao build=0.1.0-98BF8D6'); }, /for the xiao, not the handheld/);
  refuse(p => { marked(p.parts[3].data, 'LOOKOUT-IMAGE kind=handheld build=0.1.0-DE78F65'); }, /build 0\.1\.0-DE78F65, not the commit the pack names/);
  refuse(p => { marked(p.parts[3].data, 'LOOKOUT-IMAGE kind=handheld build=0.1.0-98BF8D6+'); }, /not the commit the pack names/);
  refuse(p => { marked(p.parts[3].data, ''); }, /does not say what it is/);
  // Whatever byte the linker put before the mark is not part of it (a real image had a letter there).
  { const p = fetched(); p.parts[3].data[63] = 0x42; assert.ok(F.checkPieces(p)); }
  refuse(p => { marked(p.parts[3].data, 'LOOKOUT-IMAGE kind=xiao build=0.1.0-98BF8D6', 400); }, /does not say what it is/);   // Two marks that disagree.
  // The settings kept out of reach are the table's, whatever the plan said or left out.
  const silent = fetched(); delete silent.nvs;
  assert.deepEqual(F.checkPieces(silent).nvs, { offset: 0x9000, size: 0x5000 });
});

// The 4.3" board: another chip, its own table with the start-up choice at the far end, and its program's own mark.
const manager = () => {
  const image = n => { const raw = new Uint8Array(n); raw[0] = F.IMAGE_MAGIC; return raw; };
  const rows = join(entry('nvs', 1, 2, 0x9000, 0x6000), entry('phy_init', 1, 1, 0xF000, 0x1000), entry('ota_0', 0, 0x10, 0x10000, 0x5F0000),
    entry('ota_1', 0, 0x11, 0x600000, 0x5F0000), entry('otadata', 1, 0, 0xBF0000, 0x2000));
  const at = (file, offset, data) => ({ file, offset, bytes: data.length, sha256: H, md5: M, data });
  return { chip: 'esp32s31', kind: 'manager43', commit: '98bf8d6', flashBytes: 16 << 20, nvs: { offset: 0x9000, size: 0x6000 },
    parts: [at('bootloader.bin', 0x2000, image(22352)), at('partitions.bin', 0x8000, join(rows, blank(3072 - rows.length))),
      at('otadata.bin', 0xBF0000, blank(0x2000)), at('firmware.bin', 0x10000, marked(image(2654816), 'LOOKOUT-BOARD-IMAGE board=1 build=0.3.0-98BF8D6'))] };
};
test('the 4.3" handheld\'s pack is taken for that board and chip alone', () => {
  assert.ok(F.checkPieces(F.validatePlan(manager())));
  const refuse = (change, why) => { const p = manager(); change(p); assert.throws(() => F.checkPieces(F.validatePlan(p)), why); };
  refuse(p => { p.chip = 'esp32c5'; }, /wrong shape/);
  refuse(p => { p.kind = 'handheld'; }, /wrong shape/);
  refuse(p => { p.chip = 'esp32c5'; p.kind = 'handheld'; }, /not the layout this page knows/);
  refuse(p => { p.parts[1].data = layout(); }, /not the layout this page knows/);
  refuse(p => { p.parts[2].offset = 0xE000; }, /saved settings/);
  refuse(p => { marked(p.parts[3].data, 'LOOKOUT-BOARD-IMAGE board=2 build=0.3.0-98BF8D6'); }, /marked for board 2/);
  refuse(p => { marked(p.parts[3].data, 'LOOKOUT-BOARD-IMAGE board=1 build=0.3.0-98BF8D6+'); }, /not the commit the pack names/);
  refuse(p => { marked(p.parts[3].data, 'LOOKOUT-BOARD-IMAGE board=1 build=0.3.0-DE78F65'); }, /not the commit the pack names/);
  refuse(p => { marked(p.parts[3].data, 'LOOKOUT-IMAGE kind=handheld build=0.3.0-98BF8D6'); }, /does not say which board/);
  { const p = fetched(); p.chip = 'esp32s31'; assert.throws(() => F.validatePlan(p), /wrong shape/); }
  for (const kind of F.KINDS) for (const chip of ['ESP32-C5', 'ESP32-S31', 'ESP32-C6', undefined])
    assert.equal(F.chipProblem(kind, chip) === '', chip === (kind === 'manager43' || kind === 's31zero' ? 'ESP32-S31' : 'ESP32-C5'), `${kind} on ${chip}`);
  assert.equal(F.layoutFamily(manager().parts[1].data), F.familyOf('manager43'));
  assert.equal(F.familyOf('xiao'), 'node'); assert.equal(F.familyOf('handheld'), '3.5" handheld');
  const page = readFileSync(new URL('../app.mjs', import.meta.url), 'utf8');
  assert.match(page, /against = board && plan \? F\.chipProblem\(plan\.kind, facts\.chip\)/);
});

// The ESP32-S31-Zero node: the 4.3" board's chip, a node's marks, and a table of its own.
const zero = () => {
  const image = n => { const raw = new Uint8Array(n); raw[0] = F.IMAGE_MAGIC; return raw; };
  const rows = join(entry('nvs', 1, 2, 0x9000, 0x5000), entry('otadata', 1, 0, 0xE000, 0x2000), entry('ota_0', 0, 0x10, 0x10000, 0x300000), entry('ota_1', 0, 0x11, 0x310000, 0x300000));
  const at = (file, offset, data) => ({ file, offset, bytes: data.length, sha256: H, md5: M, data });
  const program = marked(marked(image(65536), 'LOOKOUT-IMAGE kind=s31zero build=0.5.0-98BF8D6'), 'LOOKOUT-NODE-IMAGE build=3110 board=3', 400);
  return { chip: 'esp32s31', kind: 's31zero', commit: '98bf8d6', flashBytes: 32 << 20, nodeBuild: 3110, nodeBoard: 3, nvs: { offset: 0x9000, size: 0x5000 },
    parts: [at('bootloader.bin', 0x2000, image(22352)), at('partitions.bin', 0x8000, join(rows, blank(3072 - rows.length))),
      at('otadata.bin', 0xE000, blank(0x2000)), at('firmware.bin', 0x10000, program)] };
};
test('the ESP32-S31-Zero\'s pack is taken for that board and chip alone', () => {
  assert.ok(F.checkPieces(F.validatePlan(zero())));
  const refuse = (change, why) => { const p = zero(); change(p); assert.throws(() => F.checkPieces(F.validatePlan(p)), why); };
  refuse(p => { p.chip = 'esp32c5'; }, /wrong shape/);
  refuse(p => { p.nodeBoard = 1; }, /marked for another board/);
  refuse(p => { p.nodeBuild = 3109; }, /node build 3110, not the 3109/);
  refuse(p => { p.parts[1].data = manager().parts[1].data; }, /not the layout this page knows/);
  refuse(p => { p.parts[3].data = manager().parts[3].data; p.parts[3].bytes = p.parts[3].data.length; }, /does not say what it is/);
  // The 4.3" board has the same chip: its flash is half the size, and it is refused for that.
  assert.match(F.flashProblem(zero(), 16 << 20), /smaller/);
  assert.equal(F.flashProblem(zero(), 32 << 20), '');
  assert.equal(F.layoutFamily(zero().parts[1].data), F.familyOf('s31zero'));
  assert.notEqual(F.familyOf('s31zero'), F.familyOf('xiao'));
});

test('node packs require the flash sizes observed for their board type', () => {
  const node = { ...goodPlan(), kind: 'xiao', flashBytes: 8 << 20 };
  const dongle = { ...node, kind: 'tdongle', nodeBoard: 2 };
  assert.equal(F.flashProblem(node, 8 << 20), '');
  assert.match(F.flashProblem(node, 16 << 20), /not a node/);
  assert.match(F.flashProblem(node, 32 << 20), /not a node/);
  assert.match(F.flashProblem(node, 4 << 20), /smaller/);
  assert.equal(F.flashProblem(dongle, 8 << 20), '');
  assert.equal(F.flashProblem(dongle, 16 << 20), '');
  assert.match(F.flashProblem(dongle, 32 << 20), /not a node/);
  assert.equal(F.flashProblem(goodPlan(), 32 << 20), '');
  assert.equal(F.flashProblem(goodPlan(), 16 << 20), '');
  assert.match(F.flashProblem(goodPlan(), 8 << 20), /smaller/);
  assert.match(F.flashProblem(goodPlan(), 0), /could not be read/);
});

test('what a board carries now is told apart by its layout', () => {
  assert.equal(F.layoutFamily(layout()), '3.5" handheld');
  assert.equal(F.layoutFamily(join(entry('nvs', 1, 2, 0x9000, 0x5000), entry('otadata', 1, 0, 0xE000, 0x2000), entry('app0', 0, 0x10, 0x10000, 0x330000),
    entry('app1', 0, 0x11, 0x340000, 0x330000), entry('spiffs', 1, 130, 0x670000, 0x180000), entry('coredump', 1, 3, 0x7F0000, 0x10000))), 'node');
  assert.equal(F.layoutFamily(table()), '');
  assert.equal(F.layoutFamily(blank(64)), '');
});

test('the page asks which board, stops on a replaced pack, and drops a late answer', async () => {
  const { readFile } = await import('node:fs/promises');
  const page = await readFile(new URL('../app.mjs', import.meta.url), 'utf8'), html = await readFile(new URL('../index.html', import.meta.url), 'utf8');
  assert.match(html, /id="thiskind"/);
  assert.match(page, /\$\('write'\)\.disabled = [^\n]*!kindOk \|\| !!moved/);
  assert.match(page, /await samePack\(\);\s+await sameBoard\(\);/);
  // And again after the save, as the last things before the write.
  assert.match(page, /await saveFirst64k\(\);\s+\/\/[^\n]*\n\s+await samePack\(\);\s+await sameBoard\(\);\s+await writeThese\(plan\.parts\);/);
  assert.match(page, /if \(mine !== asked\) return;/);
  assert.match(page, /return F\.checkPieces\(got\);/);
  assert.match(page, /addEventListener\('disconnect'/);
});

test('a board with a screen just written: the page asks whether others are paired, and never sends an owner of paired boards to NEW KEY', async () => {
  const { readFile } = await import('node:fs/promises');
  const page = await readFile(new URL('../app.mjs', import.meta.url), 'utf8'), html = await readFile(new URL('../index.html', import.meta.url), 'utf8');
  assert.deepEqual(F.KINDS.filter(F.hasScreen), ['handheld', 'manager43']);
  for (const id of ['askpaired', 'askyes', 'askno', 'pairstep']) assert.equal(html.split(`id="${id}"`).length, 2, id);
  // Asked only once the write was read back, shown only when nothing runs, and gone at the next Connect.
  const write = page.slice(page.indexOf("$('write').onclick"), page.indexOf("$('restore').onclick"));
  assert.ok(write.indexOf('writeThese(plan.parts)') < write.indexOf('pairAsk = F.hasScreen(plan.kind)') && write.includes('pairAsk = F.hasScreen(plan.kind)'));
  assert.match(page, /\$\('askpaired'\)\.hidden = !pairAsk \|\| busy;/);
  assert.match(page, /\$\('connect'\)\.onclick = async \(\) => \{\n  pairAsk = false;/);
  assert.match(page.slice(page.indexOf("$('askyes').onclick")), /Do not press NEW KEY/);
  assert.doesNotMatch(html, /NEW KEY the first time|\(optional\)/);
});

test('same suffix after swapping boards must stop the write', async () => {
  const {readFileSync} = await import('node:fs');
  const page = readFileSync(new URL('../app.mjs', import.meta.url), 'utf8');
  const pair = ['02', '06'].map(first => first + ':00'.repeat(5));
  const original = {address: pair[0]};
  const suffix = F.tailOf(original.address);
  const check = Function('loader','facts','board','$','F', page.match(/async function sameBoard\(\) \{[\s\S]*?\n\}/)[0] + '\nreturn sameBoard;');
  const connected = address => check({chip:{readMac:async()=>address}},original,{tail:suffix},()=>({value:suffix}),F)();
  await connected(pair[0]);
  await assert.rejects(connected(pair[1]));
});

test('only the chosen port is tried again', () => {
  const chosen = {}, other = {}, later = {};
  assert.equal(F.nextPort(chosen, [other, chosen]), chosen);
  assert.equal(F.nextPort(chosen, [other]), null);            // Gone: another board is never taken,
  assert.equal(F.nextPort(chosen, [other, later]), null);     // nor one that shows up afterwards.
  assert.equal(F.nextPort(chosen, []), null);
});

// ---- The node images a handheld carries in its own flash: a sixth part of its table, a fifth piece of its pack.
// A node's program as it says what it is: whose, for which board, from which commit, and which node build.
function nodeProgram(kind, board, build, bytes = 8192, text = `LOOKOUT-IMAGE kind=${kind} build=0.1.0-98BF8D6`) {
  const raw = new Uint8Array(bytes); raw[0] = F.IMAGE_MAGIC;
  marked(raw, text, 64); marked(raw, `LOOKOUT-NODE-IMAGE build=${build} board=${board}`, 200);
  return raw;
}
// The file as tools/node_pack.py lays it out: one sector that says what is where, then each image on a sector.
function nodesFile(images) {
  const SECTOR = 4096, head = blank(SECTOR), view = new DataView(head.buffer), bodies = [];
  head.set(new TextEncoder().encode('LKNODES1')); head[8] = images.length; head[9] = head[10] = head[11] = 0;
  let at = SECTOR;
  images.forEach((image, i) => {
    const line = 16 + 16 * i, last = i === images.length - 1;
    head[line] = image.board; head[line + 1] = 0; view.setUint16(line + 2, image.build, true);
    view.setUint32(line + 4, at, true); view.setUint32(line + 8, image.data.length, true);
    view.setUint16(line + 12, 16 + 16 * images.length, true); view.setUint16(line + 14, 1, true);
    bodies.push(last ? image.data : join(image.data, blank((SECTOR - image.data.length % SECTOR) % SECTOR)));
    at += bodies[i].length;
  });
  view.setUint32(12, at, true);
  view.setUint32(SECTOR - 4, F.crc32(head.subarray(0, SECTOR - 4)), true);
  return join(head, ...bodies);
}
const sealed = data => { new DataView(data.buffer).setUint32(4092, F.crc32(data.subarray(0, 4092)), true); return data; };
const layoutWithNodes = () => join(entry('nvs', 1, 2, 0x9000, 0x5000), entry('otadata', 1, 0, 0xE000, 0x2000),
  entry('app0', 0, 0x10, 0x10000, 0x600000), entry('app1', 0, 0x11, 0x610000, 0x600000), entry('coredump', 1, 3, 0xC10000, 0x10000),
  entry('nodes', 0x40, 0, 0xC20000, 0x3E0000), Uint8Array.of(0xEB, 0xEB), blank(3072 - 6 * 32 - 2));
const twoNodes = () => [{ board: 1, build: 21, data: nodeProgram('xiao', 1, 21, 8192) }, { board: 2, build: 21, data: nodeProgram('tdongle', 2, 21, 12304) }];
const withNodes = (plan, images = twoNodes()) => {
  const data = nodesFile(images);
  plan.parts.push({ file: 'nodes.bin', offset: 0xC20000, bytes: data.length, sha256: H, md5: M });
  plan.nodeImages = images.map(i => ({ board: i.board, build: i.build, bytes: i.data.length }));
  return data;
};
const fetchedWithNodes = images => {
  const plan = fetched();
  plan.parts[1].data = layoutWithNodes();
  const data = withNodes(plan, images);
  plan.parts[4].data = data;
  return plan;
};

test('the file of node images is read as the tool lays it out, and not otherwise', () => {
  assert.equal(F.crc32(new TextEncoder().encode('123456789')), 0xCBF43926);                // The CRC zlib and the tool use.
  const data = nodesFile(twoNodes());
  assert.deepEqual(F.nodeImages(data), [{ board: 1, build: 21, offset: 4096, bytes: 8192 }, { board: 2, build: 21, offset: 12288, bytes: 12304 }]);
  assert.equal(data.length, 12288 + 12304);                                                 // It ends with its last image.
  assert.equal(F.nodeImages(null), null);
  assert.equal(F.nodeImages(blank(8192)), null);
  // Another product's program left where the part is: an image header and all, and no pack.
  const program = new Uint8Array(8192).map((_, i) => (i * 131 + (i >> 5)) & 255);
  program.set([0xE9, 6, 0x02, 0x4F, 0x00, 0x10, 0x80, 0x40, 0xEE, 0, 0, 0, 0x17, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1]);
  assert.equal(F.nodeImages(program), null);
  const named = program.slice(); named.set(data.subarray(0, 8));
  assert.equal(F.nodeImages(named), null);
  assert.equal(F.nodeImages(sealed(named)), null);
  assert.equal(F.nodeImages(data.subarray(0, data.length - 4)), null);                      // Cut short.
  for (const at of [0, 8, 13, 16, 20, 2000, 4095]) { const b = data.slice(); b[at] ^= 1; assert.equal(F.nodeImages(b), null, 'byte ' + at); }
  const refused = change => { const b = data.slice(); change(b, new DataView(b.buffer)); return F.nodeImages(sealed(b)) === null; };
  assert.ok(!refused(() => {}));
  assert.ok(refused(b => { b[8] = 0; }) && refused(b => { b[8] = 9; }) && refused(b => { b[9] = 1; }));
  assert.ok(refused(b => { b[32] = 1; }));                                                  // Two images for one board.
  assert.ok(refused(b => { b[16] = 0; }) && refused((b, v) => { v.setUint16(18, 0, true); }) && refused((b, v) => { v.setUint32(24, 0, true); }));
  assert.ok(refused((b, v) => { v.setUint32(20, 4097, true); }) && refused((b, v) => { v.setUint32(36, 8192, true); }));   // Not on a sector; over the image before it.
  assert.ok(refused((b, v) => { v.setUint32(40, 12305, true); }));                          // Past the end.
});

test('a 3.5" handheld plan may carry the node images as a fifth piece, and only a 3.5" handheld\'s', () => {
  const good = () => { const p = goodPlan(); withNodes(p); return p; };
  assert.ok(F.validatePlan(good()));
  assert.ok(F.validatePlan(goodPlan()));                                                    // A pack from before, four pieces, as ever.
  const refuse = (change, why) => { const p = good(); change(p); assert.throws(() => F.validatePlan(p), why); };
  refuse(p => { p.parts[4].file = 'more.bin'; }, /unexpected file/);
  refuse(p => { p.parts[4].offset = 0xC10000; }, /wrong address/);
  refuse(p => { p.parts[4].bytes = 0x3E0004; }, /too large|past the end/);
  refuse(p => { p.parts[4].bytes += 1; }, /bad size/);
  refuse(p => { p.parts.push({ ...p.parts[4] }); }, /wrong shape/);
  refuse(p => { p.kind = 'xiao'; p.flashBytes = 8 << 20; p.nodeBuild = 21; p.nodeBoard = 1; }, /wrong shape/);
  refuse(p => { delete p.nodeImages; }, /do not go together/);
  refuse(p => { p.nodeImages = []; }, /which node images/);
  refuse(p => { p.nodeImages[0].build = '21'; }, /which node images/);
  refuse(p => { p.nodeImages = 'two'; }, /which node images/);
  assert.throws(() => F.validatePlan({ ...goodPlan(), nodeImages: [{ board: 1, build: 21, bytes: 8192 }] }), /do not go together/);
});

test('a 3.5" handheld pack\'s node images are checked against its table and against what each says of itself', () => {
  assert.ok(F.checkPieces(fetchedWithNodes()));
  assert.ok(F.checkPieces(fetched()));                                                      // Five parts and four pieces: a pack from before.
  // The table with the part and no images: let through, the board keeps what the part held.
  { const p = fetched(); p.parts[1].data = layoutWithNodes(); assert.ok(F.checkPieces(p)); }
  const refuse = (change, why, images) => { const p = fetchedWithNodes(images); change(p); assert.throws(() => F.checkPieces(p), why); };
  refuse(p => { p.parts[1].data = layout(); }, /no part for them/);                         // Images, and the table from before.
  refuse(p => { p.parts[4].offset = 0xC30000; }, /not aimed at their part/);
  refuse(p => { p.parts[4].data = p.parts[4].data.slice(0, -4); p.parts[4].bytes -= 4; }, /not a whole file/);
  refuse(p => { p.parts[4].data[2000] ^= 1; }, /not a whole file/);
  refuse(p => { p.parts[4].data = blank(8192); p.parts[4].bytes = 8192; }, /not a whole file/);
  refuse(p => { p.nodeImages[1].build = 22; }, /not the boards, builds and sizes its plan names/);
  refuse(p => { p.nodeImages.pop(); }, /not the boards, builds and sizes its plan names/);
  // Each image says what it is, as a node's own pack must: board, node build, product and commit.
  const one = (kind, board, build, text) => [{ board, build, data: nodeProgram(kind, board, build, 8192, text) }];
  refuse(() => {}, /for the tdongle, not the xiao/, one('tdongle', 1, 21));
  refuse(() => {}, /marked for node board 2, not this pack's \(1\)/, [{ board: 1, build: 21, data: nodeProgram('xiao', 2, 21) }]);
  refuse(() => {}, /node build 20, not the 21/, [{ board: 1, build: 21, data: nodeProgram('xiao', 1, 20) }]);
  refuse(() => {}, /not the commit the pack names/, one('xiao', 1, 21, 'LOOKOUT-IMAGE kind=xiao build=0.1.0-DE78F65'));
  refuse(() => {}, /Skinwalker's, not Lookout's/, one('xiao', 1, 21, 'SKINWALKER-IMAGE kind=xiao build=0.1.0-98BF8D6'));
  refuse(() => {}, /a board this page does not know \(4\)/, one('s31', 4, 21));
  refuse(p => { p.parts[4].data[4096] = 0; }, /not a program/);
  assert.ok(F.checkPieces(fetchedWithNodes(one('xiao', 1, 21))));                           // One board's image alone is a file of them too.
});

test('a board on the table from before is a 3.5" handheld still, and is told apart from the pack\'s table', () => {
  assert.equal(F.layoutFamily(layoutWithNodes()), '3.5" handheld');
  assert.equal(F.layoutFamily(layout()), '3.5" handheld');
  // The page asks for a tick before it gives a board another table: an older board and a newer pack, or the other way.
  assert.ok(!F.sameTable(layout(), layoutWithNodes()) && F.sameTable(layoutWithNodes(), layoutWithNodes()));
  // A part of another size or kind in that place is neither layout.
  const other = join(layout().subarray(0, 5 * 32), entry('nodes', 1, 0x40, 0xC20000, 0x3E0000), Uint8Array.of(0xEB, 0xEB), blank(94));
  assert.equal(F.layoutFamily(other), '');
  { const p = fetchedWithNodes(); p.parts[1].data = join(other, blank(3072 - other.length)); assert.throws(() => F.checkPieces(p), /not the layout this page knows/); }
  // Another product's table, its settings and start-up choice in other places and a program where the node images
  // go: not a handheld's by the page's reading, and not the pack's table, so Write waits for the tick and then
  // writes every piece of the pack. The page has no write of fewer.
  const theirs = join(entry('nvs', 1, 2, 0x9000, 0x6000), entry('otadata', 1, 0, 0xF000, 0x2000), entry('app0', 0, 0x10, 0x20000, 0x700000),
    entry('app1', 0, 0x11, 0x720000, 0x700000), entry('storage', 1, 130, 0xE20000, 0x1E0000));
  assert.equal(F.layoutFamily(theirs), '');
  assert.ok(!F.sameTable(theirs, layoutWithNodes()) && !F.sameTable(theirs, layout()));
});

test('a folder assembled again with other node images is another pack', () => {
  const made = 1797058140, plan = () => { const p = { ...goodPlan(), assembledAt: made }; withNodes(p); return p; };
  assert.equal(F.packChanged(plan(), plan()), '');
  const other = plan(); other.nodeImages[0].build = 22;
  assert.notEqual(F.packChanged(plan(), other), '');
  assert.notEqual(F.packChanged(plan(), { ...goodPlan(), assembledAt: made }), '');         // The same 3.5" handheld without them.
});
