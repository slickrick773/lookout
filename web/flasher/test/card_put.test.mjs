// SPDX-License-Identifier: MIT
// card_put.mjs against the handheld's own logic, at the desk. The handheld is
// build/card-put-device (tests/card_put_device.cpp: src/card_put.h with a folder for a card)
// and the port is its two pipes dressed as a SerialPort's streams. No board and no serial
// port is opened. Made-up contents only. Run: make card-put-test
import test from 'node:test';
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { createHash, webcrypto } from 'node:crypto';
import { mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import * as P from '../card_put.mjs';

globalThis.crypto ??= webcrypto;
const DEVICE = fileURLToPath(new URL('../../../build/card-put-device', import.meta.url));
const HEADER = readFileSync(new URL('../../../src/card_put.h', import.meta.url), 'utf8');

// Line ends, returns, zeros and everything else.
function madeUp(count, seed) {
  const out = new Uint8Array(count);
  let state = seed >>> 0;
  for (let i = 0; i < count; i++) {
    state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
    const pick = state >>> 24;
    out[i] = pick < 40 ? 10 : pick < 70 ? 13 : pick < 90 ? 0 : (state >>> 16) & 255;
  }
  return out;
}
function handheld(...options) {
  const folder = mkdtempSync(join(tmpdir(), 'card-put-'));
  const child = spawn(DEVICE, [folder, ...options], { stdio: ['pipe', 'pipe', 'inherit'] });
  child.stdin.on('error', () => {});                           // The cable pulled: writes go nowhere.
  const sent = [];
  const writable = new WritableStream({ write(chunk) { sent.push(Buffer.from(chunk)); child.stdin.write(chunk); } });
  // As a SerialPort does: a reader that is cancelled ends its stream, and the port has a new one.
  const chunks = [];
  let wake = null, ended = false, current = null;
  const stir = () => { wake?.(); wake = null; };
  child.stdout.on('data', chunk => { chunks.push(new Uint8Array(chunk)); stir(); });
  child.stdout.on('end', () => { ended = true; stir(); });
  const stream = () => {
    let cancelled = false;
    return new ReadableStream({
      async pull(controller) {
        while (!chunks.length && !ended && !cancelled) await new Promise(done => { wake = done; });
        if (cancelled) return;
        if (chunks.length) controller.enqueue(chunks.shift()); else controller.close();
      },
      cancel() { cancelled = true; current = null; stir(); },
    }, { highWaterMark: 0 });
  };
  const port = { get readable() { return current ??= stream(); }, writable };
  const file = name => readFileSync(join(folder, name));
  const done = () => { child.kill(); rmSync(folder, { recursive: true, force: true }); };
  return { folder, port, file, done, sent, list: () => readdirSync(folder).sort() };
}
const quick = { answerMs: 250, laterMs: 50 };
const same = (a, b) => Buffer.compare(Buffer.from(a), Buffer.from(b)) === 0;

test('the line, the names and the sizes are the 3.5" handheld\'s', () => {
  assert.ok(existsSync(DEVICE), 'build/card-put-device first: make card-put-test');
  assert.equal(P.frame('?'), 'put ? 6464c2b0\n');
  assert.equal(P.crc32('123456789'), 0xCBF43926);
  for (const name of Object.keys(P.ALLOWED)) assert.ok(HEADER.includes(`"${name}"`), name);
  assert.equal(HEADER.match(/\{"[a-z0-9_.]+",(?:vendorsMost|imageMost|descriptionMost|textMost)\}/g).filter((one) => !one.includes('lookout_board_')).length, Object.keys(P.ALLOWED).length);
  assert.ok(HEADER.includes(`pieceUsual=${P.PIECE}`) && HEADER.includes(`pieceMost=${P.PIECE_MOST}`));
  assert.equal(P.ALLOWED['vendors.bin'], 8 * 1024 * 1024);
  assert.equal(P.ALLOWED['lookout_node_2.bin'], 3264 * 1024);
  assert.equal(P.ALLOWED['lookout_node_3.upd'], 1023);
  assert.equal(P.ALLOWED['lookout_card.json'], 64 * 1024);
  assert.equal(P.ALLOWED['vendors_notice.txt'], 64 * 1024);
  assert.equal(P.frame(`d ${8 * 1024 * 1024 - 1} ${'A'.repeat(200)}`).length, 224);
  for (const [name, size] of [['notes.txt', 10], ['../vendors.bin', 10], ['vendors.bin', 0], ['vendors.bin', 8 * 1024 * 1024 + 1],
    ['lookout_node_1.upd', 1024], ['lookout_node_4.bin', 10], ['toString', 10]]) assert.throws(() => P.check(name, size), RangeError);
  // Every word the handheld can refuse a begin or end a transfer with has something to show for it.
  for (const word of ['name', 'size', 'nocard', 'recording', 'update', 'busy', 'card', 'hash', 'swap', 'quiet', 'idle']) {
    assert.ok(HEADER.includes(`"${word}"`) && P.WORDS[word], word);
  }
});

test('three files through a port full of the 3.5" handheld\'s other lines', async () => {
  const h = handheld('--chatter');
  try {
    const names = madeUp(60001, 1), image = madeUp(41000, 2), words = madeUp(300, 3);
    writeFileSync(join(h.folder, 'vendors.bin'), madeUp(7000, 4));
    const put = new P.CardPut(h.port, quick);
    assert.deepEqual(await put.hello(5000), { ok: true, at: 0, why: 'idle' });
    const seen = [];
    for (const [name, bytes] of [['vendors.bin', names], ['lookout_node_1.bin', image], ['lookout_node_1.upd', words]]) {
      const result = await put.send(name, bytes, (at, of) => seen.push([at, of]));
      assert.equal(result.bytes, bytes.length);
      assert.equal(result.unanswered, 0);
      assert.ok(same(h.file(name), bytes), name);
    }
    assert.deepEqual(h.list(), ['lookout_node_1.bin', 'lookout_node_1.upd', 'vendors.bin']);
    assert.deepEqual(seen[0], [150, 60001]);
    assert.ok(put.otherLines > 1000);
    // Nothing of a file went out as itself: every byte sent is printable or a line end.
    const all = Buffer.concat(h.sent);
    assert.ok(all.every(b => b === 10 || (b >= 32 && b < 127)));
    assert.ok(Math.max(...all.toString('latin1').split('\n').map(line => line.length)) + 1 <= 224);
    // The SHA-256 sent is the one any other tool would give.
    assert.ok(all.toString('latin1').includes(createHash('sha256').update(names).digest('hex')));
    await put.close();
  } finally { h.done(); }
});

test('answers lost and torn, lines garbled: the file still arrives whole', async () => {
  const h = handheld('--chatter', '--drop', '1', '--drop', '6', '--drop', '7', '--tear', '12', '--garble', '20', '--garble', '33', '--drop', '405', '--tear', '407');
  try {
    const names = madeUp(60001, 1);
    writeFileSync(join(h.folder, 'vendors.bin'), madeUp(7000, 4));
    const put = new P.CardPut(h.port, quick);
    const result = await put.send('vendors.bin', names);
    assert.ok(same(h.file('vendors.bin'), names));
    assert.deepEqual(h.list(), ['vendors.bin']);
    assert.ok(result.unanswered >= 5, JSON.stringify(result));
    assert.equal(result.refused, 2);
    await put.close();
  } finally { h.done(); }
});

test('busy is waited for; a recording, an update and no card are told', async () => {
  const words = madeUp(300, 3), old = madeUp(7000, 4), names = madeUp(60001, 1);
  let h = handheld('--gate', 'busy', '--gate-clear-after-ms', '400');
  try {
    const put = new P.CardPut(h.port, quick);
    await put.send('lookout_node_2.upd', words);
    assert.ok(same(h.file('lookout_node_2.upd'), words));
    await put.close();
  } finally { h.done(); }
  h = handheld('--gate', 'nocard');
  try {
    const put = new P.CardPut(h.port, { ...quick, readyMs: 300 });
    await assert.rejects(put.send('vendors.bin', names), problem => problem instanceof P.Refused && problem.why === 'nocard');
    assert.deepEqual(h.list(), []);
    await put.close();
  } finally { h.done(); }
  for (const word of ['recording', 'update']) {
    for (const options of [['--gate', word], ['--gate-at-line', '40', word]]) {
      h = handheld(...options);
      try {
        writeFileSync(join(h.folder, 'vendors.bin'), old);
        const put = new P.CardPut(h.port, quick);
        await assert.rejects(put.send('vendors.bin', names), problem => problem instanceof P.Refused && problem.why === word && !!problem.message);
        assert.deepEqual(h.list(), ['vendors.bin']);
        assert.ok(same(h.file('vendors.bin'), old));
        await put.close();
      } finally { h.done(); }
    }
  }
});

test('a changed file is refused, a pulled cable is given up on, a stopped transfer is carried on', async () => {
  const old = madeUp(7000, 4), names = madeUp(60001, 1);
  let h = handheld('--flip');
  try {
    writeFileSync(join(h.folder, 'vendors.bin'), old);
    const put = new P.CardPut(h.port, quick);
    await assert.rejects(put.send('vendors.bin', names), problem => problem instanceof P.Refused && problem.why === 'hash');
    assert.deepEqual(h.list(), ['vendors.bin']);
    assert.ok(same(h.file('vendors.bin'), old));
    await put.close();
  } finally { h.done(); }
  h = handheld('--die-at-line', '50');
  try {
    writeFileSync(join(h.folder, 'vendors.bin'), old);
    const put = new P.CardPut(h.port, { ...quick, tries: 4 });
    const began = Date.now();
    await assert.rejects(put.send('vendors.bin', names), P.Silent);
    assert.ok(Date.now() - began < 5000);
    assert.ok(same(h.file('vendors.bin'), old));
    await put.close();
  } finally { h.done(); }
  h = handheld();
  try {
    const first = new P.CardPut(h.port, quick);
    const sha = createHash('sha256').update(names).digest('hex');
    assert.deepEqual(await first.ask(`b vendors.bin ${names.length} ${sha}`), { ok: true, at: 0, why: 'go' });
    for (let at = 0; at < 30000;) {
      const answer = await first.ask(`d ${at} ${Buffer.from(names.subarray(at, at + 150)).toString('base64')}`);
      assert.ok(answer.ok && answer.why === 'go');
      at = answer.at;
    }
    await first.close();                                       // The page was reloaded: the streams are free again.
    const second = new P.CardPut(h.port, quick);
    const result = await second.send('vendors.bin', names);
    assert.equal(result.resumedAt, 30000);
    assert.ok(same(h.file('vendors.bin'), names));
    assert.throws(() => new P.CardPut(h.port, { piece: P.PIECE_MOST + 1 }), RangeError);
    await second.close();
  } finally { h.done(); }
});
