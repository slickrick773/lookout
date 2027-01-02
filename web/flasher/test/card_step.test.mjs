// SPDX-License-Identifier: MIT
// The page's card step against the handheld's own logic, at the desk. The handheld is
// build/card-put-device (see handheld.mjs). No board and no serial port is opened; every file
// is made up. Run: make card-put-test
import test from 'node:test';
import assert from 'node:assert/strict';
import { createHash, webcrypto } from 'node:crypto';
import { existsSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { ALLOWED } from '../card_put.mjs';
import * as S from '../card_step.mjs';
import { DEVICE, handheld, madeUp, talker } from './handheld.mjs';

globalThis.crypto ??= webcrypto;
const same = (a, b) => Buffer.compare(Buffer.from(a), Buffer.from(b)) === 0;
const quick = { answerMs: 250, laterMs: 50 };

// A card pack as a plan names it, in the order the page sends it: the notice and the names, the node
// files, the list last.
const CONTENT = {
  'vendors_notice.txt': madeUp(1900, 1), 'vendors.bin': madeUp(60001, 2),
  'lookout_node_1.bin': madeUp(41000, 3), 'lookout_node_1.upd': madeUp(300, 4),
  'lookout_node_2.bin': madeUp(39000, 5), 'lookout_node_2.upd': madeUp(301, 6),
  'lookout_card.json': madeUp(1500, 7),
};
const sha = bytes => createHash('sha256').update(bytes).digest('hex');
const card = () => ({ pack: 'lookout-9.9.9-card', version: '9.9.9', made: '2026-01-01', folder: 'card',
  files: Object.entries(CONTENT).map(([file, data]) => ({ file, bytes: data.length, sha256: sha(data), what: 'made up' })) });
const plan = () => ({ chip: 'esp32c5', kind: 'handheld', commit: '98bf8d6', card: card() });

// The page's places, kept to look at afterwards.
function page(port, more = {}) {
  const said = [], marks = {}, bars = [], fetched = [];
  const link = { opens: 0, closes: 0, async open() { link.opens++; return port; }, async close() { link.closes++; } };
  const step = new S.CardStep({ link, card: card(), get: async name => { fetched.push(name); return CONTENT[name]; },
    say: text => said.push(text), bar: (sent, total) => bars.push([sent, total]), mark: (file, state) => { marks[file] = state; },
    options: quick, reachSeconds: 5, slice: 300, ...more });
  return { step, link, said, marks, bars, fetched };
}
const NAMES = Object.keys(CONTENT), TOTAL = Object.values(CONTENT).reduce((n, d) => n + d.length, 0);

test('a plan\'s card files are checked before they are trusted', () => {
  assert.ok(existsSync(DEVICE), 'build/card-put-device first: make card-put-test');
  assert.equal(S.cardOf({ chip: 'esp32c5', kind: 'handheld' }), null);          // A folder with no card pack: the page is as it was.
  assert.equal(S.cardOf(null), null);
  assert.deepEqual(S.cardOf(plan()).files.map(f => f.file), NAMES);
  const bad = (edit, why) => { const p = plan(); edit(p); assert.throws(() => S.cardOf(p), why); };
  bad(p => { p.kind = 'xiao'; }, /only a handheld pack/);
  assert.ok(S.cardOf({ ...plan(), chip: 'esp32s31', kind: 'manager43' }));
  bad(p => { p.card.folder = '../card'; }, /wrong shape/);
  bad(p => { p.card.pack = 'a pack/../x'; }, /wrong shape/);
  bad(p => { p.card.files = []; }, /wrong shape/);
  bad(p => { p.card = 'yes'; }, /wrong shape/);
  bad(p => { p.card.files[0].file = 'notes.txt'; }, /does not take/);
  bad(p => { p.card.files[0].file = '../vendors.bin'; }, /does not take/);
  bad(p => { p.card.files[0].file = 'toString'; }, /does not take/);
  bad(p => { p.card.files[1].file = 'vendors_notice.txt'; }, /named twice/);
  bad(p => { p.card.files[1].bytes = ALLOWED['vendors.bin'] + 1; }, /bad size for vendors.bin/);
  bad(p => { p.card.files[3].bytes = 1024; }, /bad size for lookout_node_1.upd/);
  bad(p => { p.card.files[2].bytes = 0; }, /bad size/);
  bad(p => { p.card.files[2].sha256 = 'A'.repeat(64); }, /bad checksum/);
  assert.equal(S.describe({ what: 'node image', build: 21 }), 'node image, build 21');
  assert.equal(S.describe({ what: 'makers\' names', prefixes: 58321 }), 'makers\' names, 58321 prefixes');
  assert.equal(S.describe({}), '');
});

test('time left is told once there is something to go by', () => {
  assert.equal(S.timeLeft(1000, 100000, 2000), '');
  assert.equal(S.timeLeft(0, 100000, 9000), '');
  assert.equal(S.timeLeft(50000, 100000, 30000), 'under a minute left');
  assert.equal(S.timeLeft(10000, 100000, 20000), 'about 3 minutes left');
  assert.equal(S.timeLeft(10000, 40000, 20000), 'about 1 minute left');
  assert.equal(S.timeLeft(100000, 100000, 20000), '');
});

test('the whole pack goes onto the card of a 3.5" handheld full of its own lines, some answers lost', async () => {
  const h = handheld(['--chatter', '--drop', '2', '--drop', '9', '--tear', '14', '--garble', '30', '--drop', '500']);
  try {
    writeFileSync(join(h.folder, 'vendors.bin'), madeUp(7000, 9));               // An older names file, replaced.
    const p = page(h.port);
    const outcome = await p.step.run();
    assert.deepEqual([outcome.ok, outcome.why, outcome.onCard, outcome.of], [true, 'done', 7, 7], outcome.text);
    assert.equal(outcome.text, 'Done: 7 files of lookout-9.9.9-card are on the card, each read back and checked by the 3.5" handheld.');
    assert.ok(outcome.unanswered >= 3 && outcome.refused >= 1, JSON.stringify(outcome));
    assert.deepEqual(h.list(), [...NAMES].sort());
    for (const name of NAMES) assert.ok(same(h.file(name), CONTENT[name]), name);
    // Asked first, then fetched, then sent in the plan's order: the small notice before anything large, the list last.
    assert.equal(p.said[0], S.SAYS.asking);
    assert.ok(p.said.indexOf(S.SAYS.fetching) > 0);
    assert.deepEqual(p.fetched, NAMES);
    const begun = h.lines().filter(line => line.startsWith('put b ')).map(line => line.split(' ')[2]);
    assert.deepEqual([...new Set(begun)], NAMES);
    assert.ok(Object.values(p.marks).every(state => state === 'on the card'));
    assert.deepEqual(p.bars.at(-1), [TOTAL, TOTAL]);
    assert.ok(p.bars.every(([sent], i) => !i || sent >= p.bars[i - 1][0]));     // The bar never goes back.
    assert.ok(p.said.some(text => /^Sending vendors.bin \(2 of 7\): \d+ %.*Keep the 3.5" handheld connected\.$/.test(text)));
    assert.ok(p.said.some(text => text === 'The 3.5" handheld is checking vendors.bin (2 of 7)…'));
    assert.deepEqual([p.link.opens, p.link.closes], [1, 1]);                     // The port is let go when the step ends.
    assert.equal(p.step.put, null);
  } finally { h.done(); }
});

// A 4.3" handheld: a serial line whose two ends must be at one speed. What goes at another speed arrives as noise, and the
// handheld goes back to the usual speed by itself. `deaf`: it never hears the fast one.
function serialLine(h, { deaf = false, revertMs = 400 } = {}) {
  let board = 115200, page = 0, held = '', timer = null;
  const speeds = [], inner = h.port.writable.getWriter(), noise = new TextEncoder().encode('~~~~\n');
  const back = () => { clearTimeout(timer); if (board !== 115200) timer = setTimeout(() => { board = 115200; }, revertMs); };
  const port = { get readable() { return h.port.readable; }, writable: new WritableStream({ async write(chunk) {
    if (page !== board || (deaf && page !== 115200)) return inner.write(noise);
    held = new TextDecoder('latin1').decode(chunk);
    await inner.write(chunk);
    const asked = /^put s (\d+) /.exec(held);
    if (asked) setTimeout(() => { board = Number(asked[1]); back(); }, 20); else back();
  } }) };
  return { speeds, now: () => board, link: { fast: S.FAST, opens: 0, closes: 0,
    async open(baud = 115200) { this.opens++; page = baud; speeds.push(baud); await new Promise(done => setTimeout(done, 40)); return port; }, async close() { this.closes++; page = 0; } } };
}
const on43 = (line, more = {}) => { const p = page(null, { link: line.link, kind: 'manager43', backMs: 500, ...more }); return p; };

test('the 4.3" handheld: the files go on a faster line, which is put back, and it is called by its name', async () => {
  const h = handheld(['--line', '--chatter', '--drop', '40']), line = serialLine(h);
  try {
    const p = on43(line), outcome = await p.step.run();
    assert.equal(outcome.text, 'Done: 7 files of lookout-9.9.9-card are on the card, each read back and checked by the 4.3" handheld.');
    for (const name of NAMES) assert.ok(same(h.file(name), CONTENT[name]), name);
    assert.deepEqual(line.speeds, [115200, 921600]);
    assert.ok(p.said.length > 3 && p.said.every(text => !text.includes('3.5"')), p.said.find(text => text.includes('3.5"')));
    assert.match(h.lines().at(-1), /^put s 115200 /);
    await new Promise(done => setTimeout(done, 60));
    assert.deepEqual([line.now(), line.link.opens, line.link.closes], [115200, 2, 2]);
  } finally { h.done(); }
});

test('a faster line that does not carry is given up, and the files go at the usual speed', async () => {
  const h = handheld(['--line']), line = serialLine(h, { deaf: true });
  try {
    const outcome = await on43(line).step.run();
    assert.ok(outcome.ok, outcome.text);
    assert.deepEqual(line.speeds, [115200, 921600, 115200]);
    for (const name of NAMES) assert.ok(same(h.file(name), CONTENT[name]), name);
  } finally { h.done(); }
  // Stopped in the middle of a file on the fast line: dropped, and the line put back.
  const other = handheld(['--line']), second = serialLine(other);
  try {
    const p = on43(second);
    p.step.bar = sent => { if (sent > 20000) p.step.stop(); };
    const outcome = await p.step.run();
    assert.deepEqual([outcome.why, outcome.file], ['stopped', 'vendors.bin']);
    assert.match(outcome.text, /has been dropped/);
    assert.deepEqual(other.list(), ['vendors_notice.txt']);
    assert.match(other.lines().at(-1), /^put s 115200 /);
  } finally { other.done(); }
});

test('a file the card does not keep whole stops the step, and the old file stays', async () => {
  const h = handheld(['--flip']);
  try {
    const old = madeUp(7000, 9);
    writeFileSync(join(h.folder, 'vendors.bin'), old);
    const p = page(h.port);
    const outcome = await p.step.run();
    assert.deepEqual([outcome.ok, outcome.why, outcome.word, outcome.file, outcome.onCard], [false, 'refused', 'hash', 'vendors_notice.txt', 0]);
    assert.equal(outcome.text, 'Stopped at vendors_notice.txt: What the card holds is not what was sent. The old file is still there. '
      + 'The card may be failing. Try again, or use a card reader. Nothing on the card was changed.');
    assert.deepEqual(h.list(), ['vendors.bin']);
    assert.ok(same(h.file('vendors.bin'), old));
    assert.equal(p.marks['vendors_notice.txt'], 'waiting');
    assert.equal(p.link.closes, 1);
  } finally { h.done(); }
});

test('no card, a recording and a node update are told before anything large is sent', async () => {
  for (const [gate, text, waited] of [
    ['nocard', 'Stopped at vendors_notice.txt: There is no card in the 3.5" handheld. Put a card in and try again. Nothing on the card was changed.', S.SAYS.nocardYet],
    ['recording', 'Stopped at vendors_notice.txt: A recording is running. Stop it first. Nothing on the card was changed.', null],
    ['update', 'Stopped at vendors_notice.txt: The 3.5" handheld is updating its nodes. Wait for it, or press STOP. Nothing on the card was changed.', null]]) {
    const h = handheld(['--gate', gate]);
    try {
      const p = page(h.port, { options: { ...quick, readyMs: 300 } });
      const outcome = await p.step.run();
      assert.deepEqual([outcome.ok, outcome.why, outcome.word, outcome.text], [false, 'refused', gate, text]);
      assert.equal(p.said.includes(waited ?? S.SAYS.nocardYet), !!waited);       // While it asks again, the page says what it waits for.
      assert.deepEqual(h.list(), []);
      assert.ok(!h.lines().some(line => line.startsWith('put d ')));             // Not a byte of a file went out.
    } finally { h.done(); }
  }
  // Busy for a moment, as after a start: waited for, said, and then the whole pack goes.
  const h = handheld(['--gate', 'busy', '--gate-clear-after-ms', '400']);
  try {
    const p = page(h.port);
    const outcome = await p.step.run();
    assert.ok(outcome.ok, outcome.text);
    assert.ok(p.said.includes(S.SAYS.busyYet));
    assert.deepEqual(h.list(), [...NAMES].sort());
  } finally { h.done(); }
  // A recording begun in the middle: the handheld drops the file, and the page says why and where it stands.
  const later = handheld(['--gate-at-line', '60', 'recording']);
  try {
    const p = page(later.port);
    const outcome = await p.step.run();
    assert.deepEqual([outcome.why, outcome.word, outcome.file, outcome.onCard], ['refused', 'recording', 'vendors.bin', 1]);
    assert.match(outcome.text, /^Stopped at vendors.bin: A recording is running\. Stop it first\. 1 file of 7 is on the card\.$/);
    assert.deepEqual(later.list(), ['vendors_notice.txt']);
  } finally { later.done(); }
});

test('Stop drops the file being sent, and the next press carries on after the files already there', async () => {
  const h = handheld();
  try {
    const first = page(h.port), done = new Set();
    first.step.bar = sent => { if (sent > CONTENT['vendors_notice.txt'].length + 20000) first.step.stop(); };
    const stopped = await first.step.run(done);
    assert.deepEqual([stopped.ok, stopped.why, stopped.file, stopped.onCard], [false, 'stopped', 'vendors.bin', 1]);
    assert.equal(stopped.text, 'Stopped. 1 file of 7 is on the card. The part of vendors.bin that was sent has been dropped. Press the button again to carry on.');
    assert.ok(stopped.at > 20000 && stopped.at < 60001);
    assert.deepEqual(h.list(), ['vendors_notice.txt']);                           // No names, and nothing half-made left behind.
    assert.deepEqual([...done], ['vendors_notice.txt']);
    assert.equal(first.link.closes, 1);
    // The next press: the notice is not sent again, and the rest goes.
    const second = page(h.port), before = h.lines().length;
    const outcome = await second.step.run(done);
    assert.equal(outcome.text, 'Done: 7 files of lookout-9.9.9-card are on the card, each read back and checked by the 3.5" handheld (6 files sent now).');
    assert.deepEqual(second.fetched, NAMES.slice(1));
    assert.ok(!h.lines().slice(before).some(line => line.startsWith('put b vendors_notice.txt ')));
    for (const name of NAMES) assert.ok(same(h.file(name), CONTENT[name]), name);
    assert.equal(done.size, 7);
  } finally { h.done(); }
  // Stopped while it waits for a handheld that never answers: said within a moment, nothing sent.
  const quiet = talker();
  try {
    const p = page(quiet.port, { reachSeconds: 30 });
    setTimeout(() => p.step.stop(), 400);
    const began = Date.now(), outcome = await p.step.run();
    assert.deepEqual([outcome.why, outcome.text], ['stopped', 'Stopped. Nothing on the card was changed. Press the button again to carry on.']);
    assert.ok(Date.now() - began < 3000);
    assert.equal(p.link.closes, 1);
  } finally { quiet.done(); }
});

test('a cable pulled in the middle is said, and the step carries on with the 3.5" handheld back', async () => {
  const first = handheld(['--die-at-line', '120']);
  const done = new Set();
  try {
    const p = page(first.port, { options: { ...quick, tries: 4 } });
    const outcome = await p.step.run(done);
    assert.deepEqual([outcome.ok, outcome.why, outcome.file, outcome.onCard], [false, 'silent', 'vendors.bin', 1]);
    assert.match(outcome.text, /^The 3.5" handheld stopped answering at \d+ % of vendors.bin\. Check the cable and that it is still running\. 1 file of 7 is on the card\. Press the button again to carry on\.$/);
    first.stop();
    const again = handheld([], first.folder);                                     // The same card, the 3.5" handheld started again.
    const q = page(again.port);
    const second = await q.step.run(done);
    assert.ok(second.ok, second.text);
    assert.deepEqual(q.fetched, NAMES.slice(1));
    assert.deepEqual(again.list().filter(name => !name.endsWith('.tmp')), [...NAMES].sort());
    for (const name of NAMES) assert.ok(same(again.file(name), CONTENT[name]), name);
    again.stop();
  } finally { first.done(); }
});

test('a board that is not a 3.5" handheld with this in its build is told apart from silence', async () => {
  const short = { reachSeconds: 1, slice: 250 };
  // Nothing at all: still in its loader, or not started.
  let board = talker();
  let p = page(board.port, short), outcome = await p.step.run();
  assert.deepEqual([outcome.ok, outcome.why, outcome.how, outcome.text], [false, 'unreached', 'silent', S.SAYS.silent]);
  assert.ok(p.said.includes(S.SAYS.nothingYet));
  assert.deepEqual(p.fetched, []);                                                // Nothing is fetched for a board that never answers.
  board.done();
  // Lines of its own and no answer: a node, or a handheld from before this.
  board = talker(() => null, 40);
  p = page(board.port, short); outcome = await p.step.run();
  assert.deepEqual([outcome.why, outcome.how, outcome.text], ['unreached', 'deaf', S.SAYS.deaf]);
  assert.ok(p.said.includes(S.SAYS.talking));
  board.done();
  // The port will not open, and then the browser no longer shows it.
  p = page(null, short); p.link.open = async () => { throw Error('in use'); };
  outcome = await p.step.run();
  assert.deepEqual([outcome.why, outcome.how, outcome.text], ['unreached', 'shut', S.SAYS.shut]);
  p = page(null, { reachSeconds: 30 }); p.link.open = async () => { throw Object.assign(Error('not shown'), { final: true }); };
  const began = Date.now(); outcome = await p.step.run();
  assert.deepEqual([outcome.why, outcome.how, outcome.text], ['unreached', 'gone', S.SAYS.gone]);
  assert.ok(Date.now() - began < 2000);
  // The port goes away while it is asked (RST pressed) and comes back as a handheld: opened again, and the pack goes.
  const h = handheld();
  try {
    const gone = talker();
    p = page(null, { reachSeconds: 10 });
    p.link.open = async () => { p.link.opens++; return p.link.opens === 1 ? gone.port : h.port; };
    setTimeout(() => gone.done(), 300);
    outcome = await p.step.run();
    assert.ok(outcome.ok, outcome.text);
    assert.deepEqual([p.link.opens, p.link.closes], [2, 2]);
  } finally { h.done(); }
});

test('an older Lookout that does not know a file is passed over for that file only', async () => {
  // A handheld that takes every name but the list and the notice, as one from before they were added would.
  let taking = null;
  const older = talker(body => {
    const [verb, a, b] = body.split(' ');
    if (verb === '?') return 'PUT,ok=1,at=0,why=idle';
    if (verb === 'b') { if (a === 'lookout_card.json' || a === 'vendors_notice.txt') return 'PUT,ok=0,at=0,why=name'; taking = { of: Number(b), at: 0 }; return 'PUT,ok=1,at=0,why=go'; }
    if (verb === 'd') { taking.at += Buffer.from(b, 'base64').length; return `PUT,ok=1,at=${taking.at},why=go`; }
    if (verb === 'e') return `PUT,ok=1,at=${taking.of},why=done`;
    return null;
  });
  try {
    const p = page(older.port);
    const outcome = await p.step.run();
    assert.deepEqual([outcome.ok, outcome.onCard, outcome.passed], [true, 5, ['vendors_notice.txt', 'lookout_card.json']]);
    assert.equal(outcome.text, 'Done: 5 files of lookout-9.9.9-card are on the card, each read back and checked by the 3.5" handheld (5 files sent now). '
      + 'This 3.5" handheld\'s Lookout does not take vendors_notice.txt, lookout_card.json: write the pack in this folder to it, then do this again.');
    assert.deepEqual([p.marks['vendors_notice.txt'], p.marks['vendors.bin']], ['not taken', 'on the card']);
  } finally { older.done(); }
});

test('a file the folder does not serve whole is not sent, and nothing else is', async () => {
  const h = handheld();
  try {
    for (const get of [async name => name === 'lookout_node_2.bin' ? CONTENT[name].slice(1) : CONTENT[name],
      async name => { if (name === 'lookout_node_2.bin') throw Error('404'); return CONTENT[name]; },
      async name => { const data = CONTENT[name].slice(); if (name === 'lookout_node_2.bin') data[5] ^= 1; return data; }]) {
      const p = page(h.port, { get });
      const outcome = await p.step.run();
      assert.deepEqual([outcome.ok, outcome.why, outcome.text], [false, 'files', 'lookout_node_2.bin could not be fetched whole from this folder. Nothing was sent.']);
    }
    assert.deepEqual(h.list(), []);
    assert.ok(h.lines().every(line => line.startsWith('put ? ')));
  } finally { h.done(); }
});

test('a folder that serves other card files than the page loaded is another pack', async () => {
  const F = await import('../flasher.mjs');
  const whole = () => ({ chip: 'esp32c5', kind: 'handheld', commit: '98bf8d6', assembledAt: 1797058140, flashBytes: 16 << 20, parts: [], card: card() });
  assert.equal(F.planLine(whole()), F.planLine(whole()));
  const without = whole(); delete without.card;
  assert.notEqual(F.planLine(whole()), F.planLine(without));
  const other = whole(); other.card.files[1].sha256 = 'c'.repeat(64);
  assert.notEqual(F.planLine(whole()), F.planLine(other));
  assert.match(F.packChanged(whole(), other), /another pack/);
  // A plan from before card files says what it always said.
  assert.ok(!F.planLine(without).includes('card'));
});

test('the page has a place for everything its script touches, and says the card can be filled from here', () => {
  const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8'), app = readFileSync(new URL('../app.mjs', import.meta.url), 'utf8');
  const ids = new Set([...app.matchAll(/(?:\$|show)\('([a-z0-9]+)'/g)].map(m => m[1]));
  for (const id of ['cardput', 'cardstop', 'cardstatus', 'cardprogress', 'cardlist', 'cardnote']) assert.ok(ids.has(id), id);
  for (const id of ids) assert.ok(html.includes(`id="${id}"`), id);
  assert.match(html, /<button id="cardput" disabled>/);                          // Nothing to press until the folder is known to carry card files.
  assert.match(html, /<button id="cardstop" hidden>/);
  assert.ok(!/does not write the card/.test(html));
  assert.match(html, /A card reader works too: unzip the release's card pack on the computer and copy the files inside its folder, not the folder, to the card's top folder\./);
});
