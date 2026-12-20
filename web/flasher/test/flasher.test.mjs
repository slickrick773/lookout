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
  assert.equal(F.flashFromId(0x1940C8), 32 << 20);   // capacity byte 0x19: what a 32 MB handheld reported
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
  refuse(p => { p.kind = 'xiao'; p.flashBytes = 8 << 20; }, /not the layout this page knows/);  // A handheld's table in a node pack.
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
  assert.equal(F.layoutFamily(layout()), 'handheld');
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
