// SPDX-License-Identifier: MIT
// The page's pairing step against the boards' own logic, at the desk: several made-up boards at once, as
// tests/pair_test.py has tools/pair.py. Every board is build/pairing-device (tests/pairing_device.cpp). No port is
// opened, and the keys are made as the test runs. Run: make pair-tool-test
import test from 'node:test';
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { webcrypto } from 'node:crypto';
import { existsSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { PairStep, sealed } from '../pair_step.mjs';

globalThis.crypto ??= webcrypto;
const DEVICE = fileURLToPath(new URL('../../../build/pairing-device', import.meta.url));

// A made-up board dressed as a SerialPort.
function board(options) {
  const child = spawn(DEVICE, options.split(' '), { stdio: ['pipe', 'pipe', 'inherit'] });
  child.stdin.on('error', () => {});
  let sent = '', heard = '', into = null;
  const port = { opened: 0, closed: 0, async open() { port.opened++; }, async close() { port.closed++; }, signals: null, async setSignals(s) { port.signals = s; },
    readable: new ReadableStream({ start(c) { into = c; } }),
    writable: new WritableStream({ write(chunk) { sent += Buffer.from(chunk).toString('latin1'); child.stdin.write(chunk); } }) };
  child.stdout.on('data', chunk => { heard += chunk.toString('latin1'); try { into.enqueue(new Uint8Array(chunk)); } catch { /* closed */ } });
  child.stdout.on('end', () => { try { into.close(); } catch { /* closed */ } });
  return { port, sent: () => sent, heard: () => heard, stop: () => child.kill() };
}
async function pair(those, more = {}, during = null) {
  const made = those.map(board), said = [], lists = [];
  const step = new PairStep({ say: t => said.push(t), list: l => lists.push(l.join('\n')), seconds: 3, waitSeconds: 3, againMs: 500, pauseMs: 50, ...more });
  during?.(step, made);
  const outcome = await step.run(made.map((m, i) => ({ name: `Board ${i + 1}`, port: m.port })));
  const text = [...said, ...lists, outcome.text].join('\n');
  // The keys handed over: in nothing the page showed, nor on any board's cable.
  for (const m of made) for (const part of m.sent().split('PAIR,TAKE,').slice(1)) {
    const key = part.slice(0, 64);
    assert.match(key, /^[0-9a-f]{64}$/); assert.notEqual(key, '0'.repeat(64));
    for (let i = 0; i < 57; i++) { const some = key.slice(i, i + 8); assert.ok(!text.includes(some)); assert.ok(!made.some(o => o.heard().includes(some))); }
  }
  for (const m of made) { m.stop(); assert.equal(m.port.closed, 1); assert.deepEqual(m.port.signals, { dataTerminalReady: true, requestToSend: true }); }
  return { outcome, text, last: lists.at(-1) ?? '', made };
}

test('a hub of eight, slow and noisy, one line spoiled on the way', async () => {
  assert.ok(existsSync(DEVICE), 'build/pairing-device first: make pair-tool-test');
  const { outcome, last } = await pair(['manager --key --give --chatter', 'handheld --chatter', 'node --round-ms 400 --chatter', 'node --garble 2', 'node --round-ms 200', 'node', 'node --chatter', 'node']);
  assert.deepEqual([outcome.ok, outcome.paired, outcome.of], [true, 7, 7]);
  const digits = /should be (\d{3} \d{3})/.exec(outcome.text)[1];
  assert.equal(last.split(digits).length - 1, 8);
});
test('GIVE KEY pressed after it asks, on a handheld', async () => {
  const { outcome, text } = await pair(['handheld --give-after-ms 600', 'node']);
  assert.ok(outcome.ok); assert.match(text, /NEW KEY, then GIVE KEY/);
});
test('nothing is changed when nobody gives, two give, or there is no screen', async () => {
  const nothing = r => r.made.every(m => !m.sent().includes('PAIR,TAKE'));
  let r = await pair(['manager --key', 'node'], { waitSeconds: 0.4 });
  assert.equal(r.outcome.why, 'nobody'); assert.ok(nothing(r));
  r = await pair(['node', 'node']); assert.equal(r.outcome.why, 'noscreen'); assert.ok(nothing(r));
  r = await pair(['manager --key --give', 'handheld --key --give', 'node']); assert.equal(r.outcome.why, 'two'); assert.ok(nothing(r));
  r = await pair(['manager --key', 'node'], {}, step => setTimeout(() => step.stop(), 400));
  assert.equal(r.outcome.why, 'stopped'); assert.ok(nothing(r));
  r = await pair(['manager --key --give']); assert.equal(r.outcome.why, 'alone');
});
test('a board that cannot save it, one pulled out and one that never answers are said; the rest are paired', async () => {
  const { outcome, last } = await pair(['manager --key --give', 'node --refuse-writes', 'node', 'node --die-at-line 2', 'node --die-at-line 1']);
  assert.deepEqual([outcome.why, outcome.paired, outcome.of], ['some', 1, 3]);
  assert.match(last, /Board 2: node, NOT PAIRED: it could not save the key/); assert.match(last, /Board 4: node, NOT PAIRED: the port closed/);
});
test('a board with another key is given this one', async () => {
  const { outcome } = await pair(['manager --key --give', 'handheld --key', 'node --key']);
  assert.deepEqual([outcome.ok, outcome.paired], [true, 2]);
});
test('the page keeps the key to itself, and is in the site', () => {
  assert.equal(sealed('123456789'), '123456789,cbf43926');
  const code = readFileSync(new URL('../pair_step.mjs', import.meta.url), 'utf8');
  assert.doesNotMatch(code, /console|localStorage|sessionStorage|indexedDB|fetch\(/);
  const page = readFileSync(new URL('../index.html', import.meta.url), 'utf8'), app = readFileSync(new URL('../app.mjs', import.meta.url), 'utf8');
  for (const id of ['pairadd', 'pairgo', 'pairstop', 'paircount', 'pairstatus', 'pairlist']) { assert.ok(page.includes(`id="${id}"`), id); assert.ok(app.includes(`'${id}'`), id); }
  assert.match(readFileSync(new URL('../assemble.py', import.meta.url), 'utf8'), /"pair_step\.mjs"/);
});
