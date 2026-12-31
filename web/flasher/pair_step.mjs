// SPDX-License-Identifier: MIT
// The page's pairing step: one board gives its key through its cable, and every other board plugged in takes it.
// What tools/pair.py does, for a browser; the words on the cable are src/pairing.h's. No browser and no board in
// here, so it runs under `node --test web/flasher/test/`.
//
//   const step = new PairStep({ say, list });
//   const outcome = await step.run([{ name, port }, ...]);     // { ok, why, text, paired, of }
//   step.stop();                                               // from a button, at any time
//
// The key is held in this program's memory while it runs and is written over at the end. It is not logged, shown or
// kept, and the giving board says it added to 32 bytes made here, so what that board prints does not hold it.
import { crc32 } from './card_put.mjs';

const IS = /PAIR,IS,(node|handheld|manager),(open|locked|shut),(-|\d{6}),([01])/;
const KEY = /(PAIR,KEY,([0-9a-f]{64}),(\d{6})),([0-9a-f]{8})/;
const TOOK = /PAIR,TOOK,(\d{6})/;
const NO = /PAIR,NO,(\w+)/;
const ANY = /PAIR,(?:IS|KEY|TOOK|NO)\b[^\r\n]*/;
const KINDS = { node: 'node', handheld: '3.5" handheld', manager: '4.3" handheld' };
const WHY = { not_giving: 'it is not giving its key', giving: 'it is giving its own key', store: 'it could not save the key',
  line: 'what was sent did not arrive whole' };
const GIVE = 'SETTINGS, NODES + PHONE, PAIRING';

const pause = ms => new Promise(done => setTimeout(done, ms));
const eight = n => n.toString(16).padStart(8, '0');
export const sealed = line => `${line},${eight(crc32(line))}`;      // A line with the CRC-32 of all before it.
const hexOf = bytes => Array.from(bytes, b => b.toString(16).padStart(2, '0')).join('');
const spaced = digits => digits.slice(0, 3) + ' ' + digits.slice(3);
const boards = n => `${n} board${n === 1 ? '' : 's'}`;
const refusal = no => no ? WHY[no] || 'it refused' : 'no answer';

// One port and what is said on it. A node looks at its cable once a round, which is a few seconds.
class Board {
  constructor({ name, port }, step) {
    Object.assign(this, { name, port, step, kind: null, state: null, digits: null, giving: false, problem: '', gone: false });
    this.lines = []; this.waiting = null;
  }
  async open() {
    await this.port.open({ baudRate: 115200 });
    this.opened = true;
    // Both raised, as the card step has them: the board keeps its text to itself otherwise, and one alone could restart it.
    await this.port.setSignals?.({ dataTerminalReady: true, requestToSend: true });
    this.reader = this.port.readable.getReader(); this.writer = this.port.writable.getWriter();
    this.pump = this.#pump();
  }
  async #pump() {
    const decoder = new TextDecoder('latin1');
    let held = '';
    try {
      for (;;) {
        const { value, done } = await this.reader.read();
        if (done) break;
        held += decoder.decode(value, { stream: true });
        for (let end; (end = held.indexOf('\n')) >= 0;) {
          const said = ANY.exec(held.slice(0, end));
          held = held.slice(end + 1);
          if (said) { this.lines.push(said[0]); this.wake(); }
        }
        if (held.length > 4096) held = held.slice(-1024);
      }
    } catch { /* The port went away. */ }
    this.gone = true; this.wake();
  }
  wake() { this.waiting?.(); this.waiting = null; }
  // The first answer that fits, or that is a refusal ({ no }); null when nothing comes. Asked again as time passes.
  async ask(line, wanted, ms) {
    const until = Date.now() + ms;
    let next = 0;
    this.lines.length = 0;
    while (Date.now() < until && !this.gone) {
      this.step.check();
      if (Date.now() >= next) {
        next = Date.now() + this.step.againMs;
        // An empty line first: whatever was left half said ends there.
        try { await this.writer.write(new TextEncoder().encode(`\n${line}\n`)); } catch { this.gone = true; break; }
      }
      if (!this.lines.length) {
        let timer;
        await Promise.race([new Promise(done => { this.waiting = done; }), new Promise(done => { timer = setTimeout(done, Math.max(1, Math.min(next, until) - Date.now())); })]);
        clearTimeout(timer); this.waiting = null;
      }
      while (this.lines.length) {
        const said = this.lines.shift(), found = wanted.exec(said), no = NO.exec(said);
        if (found) return { found };
        if (no && no[1] === 'line') { next = Math.min(next, Date.now() + this.step.lineMs); continue; }      // Not whole: again at once.
        if (no) return { no: no[1] };
      }
    }
    if (this.gone) this.problem = 'the port closed';
    return null;
  }
  async who(ms) {
    const said = await this.ask('PAIR,WHO', IS, ms);
    if (!said?.found) return false;
    const [, kind, state, digits, giving] = said.found;
    Object.assign(this, { kind, state, giving: giving === '1', digits: digits === '-' ? null : digits });
    return true;
  }
  // The key, from a board that is giving it: it comes added to 32 bytes made here, and is taken apart here.
  async key() {
    const hide = crypto.getRandomValues(new Uint8Array(32));
    const said = await this.ask(sealed('PAIR,ASK,' + hexOf(hide)), KEY, 20000);
    if (!said?.found) { this.problem ||= refusal(said?.no); return null; }
    const [, whole, mixed, digits, sum] = said.found;
    if (eight(crc32(whole)) !== sum) { this.problem = WHY.line; return null; }
    return { bytes: hide.map((b, i) => b ^ parseInt(mixed.slice(2 * i, 2 * i + 2), 16)), digits };
  }
  async take(key, ms) {
    const said = await this.ask(sealed(`PAIR,TAKE,${hexOf(key.bytes)},${Math.floor(Date.now() / 1000)}`), TOOK, ms);
    if (!said?.found) { this.problem ||= refusal(said?.no); return false; }
    // And asked again: what counts is what it has now.
    if (!await this.who(ms) || this.state !== 'locked' || this.digits !== key.digits) { this.problem ||= 'its digits are not the same'; return false; }
    return true;
  }
  async close() {
    try { await this.reader?.cancel(); } catch { /* already gone */ }
    await this.pump;
    try { this.reader?.releaseLock(); } catch { /* already released */ }
    try { this.writer?.releaseLock(); } catch { /* already released */ }
    if (this.opened) try { await this.port.close(); } catch { /* already closed */ }
  }
  line() {
    const state = this.state === 'locked' ? `paired, ${spaced(this.digits || '      ')}` : this.state === 'open' ? 'no key' : 'cannot use its key';
    return `${this.name}: ${KINDS[this.kind]}, ${state}`;
  }
}

class Stopped extends Error {}

export class PairStep {
  constructor({ say = () => {}, list = () => {}, seconds = 25, waitSeconds = 120, againMs = 8000, lineMs = 200, pauseMs = 1000 } = {}) {
    Object.assign(this, { say, list, ms: seconds * 1000, waitMs: waitSeconds * 1000, againMs, lineMs, pauseMs, stopping: false, open: [] });
  }
  stop() { this.stopping = true; for (const b of this.open) b.wake(); }
  check() { if (this.stopping) throw new Stopped(); }

  async run(ports) {
    const end = (why, text, paired = 0, of = 0) => ({ ok: why === 'paired', why, text, paired, of });
    const all = ports.map(p => new Board(p, this)), notes = [];
    this.open = all;
    let key = null;
    try {
      this.say(`Asking ${boards(all.length)}. A node may take some seconds to answer.`);
      await Promise.all(all.map(async b => { try { await b.open(); } catch { b.gone = true; notes.push(`${b.name}: could not be opened. Is another program using it?`); } }));
      const answered = await Promise.all(all.map(b => b.gone ? false : b.who(this.ms)));
      const known = all.filter((_, i) => answered[i]);
      for (const b of all) if (!b.gone && !known.includes(b)) notes.push(`${b.name}: no answer. Not a Lookout, or a build from before v0.5.0.`);
      this.list([...known.map(b => b.line()), ...notes]);
      const screens = known.filter(b => b.kind !== 'node');
      if (!screens.length) return end('noscreen', 'No board with a screen answered. Plug in a handheld of either size as well, and add it.');
      for (const until = Date.now() + this.waitMs; !screens.some(b => b.giving);) {
        this.say(screens.some(b => b.state === 'locked') ? `Now on the board that has the key: ${GIVE}, GIVE KEY.` : `None of these boards has a key. If another board of yours has one, press Stop and plug that one in too. If none has: on one with a screen, ${GIVE}, NEW KEY, then GIVE KEY.`);
        if (Date.now() > until) return end('nobody', 'Nobody pressed GIVE KEY. Nothing was changed.');
        this.check(); await pause(this.pauseMs);
        await Promise.all(screens.map(b => b.who(5000)));
      }
      const givers = screens.filter(b => b.giving), giver = givers[0];
      if (givers.length > 1) return end('two', 'Two boards are giving a key. Press GIVE KEY on one alone. Nothing was changed.');
      key = await giver.key();
      if (!key) return end('nokey', `The key did not come from ${giver.name}: ${giver.problem}. Nothing was changed.`);
      const others = known.filter(b => b !== giver), had = new Set(others.filter(b => b.state === 'locked' && b.digits === key.digits));
      if (!others.length) return end('alone', 'Only the board that gives the key answered. Add the others and press Pair again.');
      // One that has it already is given it again: that lifts its start number, which a restored backup takes back (src/pairing.h).
      this.say(`Giving the key to ${boards(others.length)}. Its six digits: ${spaced(key.digits)}.`);
      // Once begun, every board is let finish: Stop is not looked at between a board taking the key and saying so.
      this.check = () => {};
      const took = await Promise.all(others.map(b => b.take(key, this.ms)));
      await giver.take(key, this.ms);                // Its own too. A build from before this says no, and nothing is lost by it.
      const missed = others.filter((_, i) => !took[i]), paired = others.length - missed.length;
      this.list([`${giver.name}: ${KINDS[giver.kind]}, gave the key, ${spaced(key.digits)}`,
        ...others.map(b => missed.includes(b) ? `${b.name}: ${KINDS[b.kind]}, ${had.has(b) ? 'had the key, NOT GIVEN IT AGAIN' : 'NOT PAIRED'}: ${b.problem}` : b.line()), ...notes]);
      return end(missed.length ? 'some' : 'paired', `${paired} of ${others.length} paired. The six digits on the screen that gave the key should be ${spaced(key.digits)}.`
        + (missed.length ? ' Press Pair again for the rest.' : ''), paired, others.length);
    } catch (why) {
      if (why instanceof Stopped) return end('stopped', 'Stopped. Nothing was changed.');
      throw why;
    } finally {
      key?.bytes.fill(0);
      await Promise.all(all.map(b => b.close()));
      this.open = [];
    }
  }
}
