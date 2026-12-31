// SPDX-License-Identifier: MIT
// The card's small files put on a handheld's card through its cable, from a browser: the
// same lines tools/card_send.py speaks, over Web Serial. The handheld's side is
// src/card_put.h, and docs/CARD_OVER_USB.md has the whole of it. Nothing is imported: this
// file is all of it.
//
//   const put = new CardPut(port);            // a SerialPort the page has opened at 115200
//   await put.hello();                        // the board restarts when the port opens: wait for it
//   await put.send('vendors.bin', bytes, (at, of) => bar(at, of));
//   await put.close();                        // gives the port's streams back; the port stays open
//
// send() resolves with counts, or rejects with a Refused (its .why is the handheld's word)
// or a Silent. A transfer that breaks leaves the card as it was. stop() ends whatever is
// waiting with a Stopped, and drop() then has the handheld let go of what it had taken.
//
// Its tests run it against the handheld's own logic through a made-up port.

const IMAGE_MOST = 3264 * 1024, DESCRIPTION_MOST = 1023, VENDORS_MOST = 8 * 1024 * 1024, TEXT_MOST = 64 * 1024;
export const ALLOWED = Object.freeze({
  'vendors.bin': VENDORS_MOST,
  'lookout_node_1.bin': IMAGE_MOST, 'lookout_node_1.upd': DESCRIPTION_MOST,
  'lookout_node_2.bin': IMAGE_MOST, 'lookout_node_2.upd': DESCRIPTION_MOST,
  'lookout_node_3.bin': IMAGE_MOST, 'lookout_node_3.upd': DESCRIPTION_MOST,
  'lookout_card.json': TEXT_MOST, 'vendors_notice.txt': TEXT_MOST,     // The card pack's list and its notice.
});
export const PIECE = 150;        // Bytes a line: a line of 224 at most, in the board's receive queue of 256.
export const PIECE_MOST = 360;   // What the 3.5" handheld takes in one line.
const ANSWER = /^PUT,ok=([01]),at=(\d{1,9}),why=([a-z]{2,12})$/;
const LATER = new Set(['nocard', 'busy']), AGAIN = new Set(['crc', 'form', 'long']);

// What each word means, for a page to show.
export const WORDS = Object.freeze({
  name: 'The 3.5" handheld does not take a file of that name.',
  size: 'The 3.5" handheld does not take a file of that size.',
  nocard: 'There is no card in the 3.5" handheld.',
  recording: 'A recording is running. Stop it first.',
  update: 'The 3.5" handheld is updating its nodes. Wait for it, or press STOP.',
  busy: 'The card is taken up with something else. Try again in a minute.',
  card: 'The card refused a write.',
  hash: 'What the card holds is not what was sent. The old file is still there.',
  swap: 'The file could not be given its name. The old file is still there.',
  quiet: 'The 3.5" handheld heard nothing for a minute and dropped the file.',
  idle: 'The 3.5" handheld dropped the file.',
});

export class Refused extends Error {
  constructor(why, at = 0) { super(WORDS[why] || why); this.name = 'Refused'; this.why = why; this.at = at; }
}
export class Silent extends Error {
  constructor(what) { super(what); this.name = 'Silent'; }
}
// stop() was called: whoever was waiting is told so, wherever it was.
export class Stopped extends Error {
  constructor() { super('Stopped.'); this.name = 'Stopped'; }
}

const TABLE = (() => {
  const table = new Uint32Array(256);
  for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; table[n] = c >>> 0; }
  return table;
})();
// The checksum zip has, of a line's body as it is written.
export function crc32(text) {
  let crc = 0xFFFFFFFF;
  for (let i = 0; i < text.length; i++) crc = TABLE[(crc ^ text.charCodeAt(i)) & 0xFF] ^ (crc >>> 8);
  return (crc ^ 0xFFFFFFFF) >>> 0;
}
export const frame = body => `put ${body} ${crc32(body).toString(16).padStart(8, '0')}\n`;

// The handheld would refuse these too: said here before anything is sent.
export function check(name, size) {
  if (!Object.hasOwn(ALLOWED, name)) throw new RangeError(`${name}: not a file the card's top folder holds`);
  if (!size) throw new RangeError(`${name}: empty`);
  if (size > ALLOWED[name]) throw new RangeError(`${name}: ${size} bytes, and it may have ${ALLOWED[name]}`);
}

function base64(bytes) {
  let text = '';
  for (let i = 0; i < bytes.length; i++) text += String.fromCharCode(bytes[i]);
  return btoa(text);
}
async function sha256(bytes) {
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  return Array.from(digest, b => b.toString(16).padStart(2, '0')).join('');
}
const pause = ms => new Promise(done => setTimeout(done, ms));

export class CardPut {
  // `port`: an open SerialPort (or anything with .readable and .writable streams of bytes).
  // `later(why)` is told each time a begin is answered with a word that means ask again.
  constructor(port, { piece = PIECE, answerMs = 2000, tries = 8, readyMs = 90000, laterMs = 2000, endMs = 120000, later = null } = {}) {
    if (!(piece >= 1 && piece <= PIECE_MOST)) throw new RangeError(`a piece is 1 to ${PIECE_MOST} bytes`);
    Object.assign(this, { piece, answerMs, tries, readyMs, laterMs, endMs, later });
    this.unanswered = 0; this.refused = 0; this.otherLines = 0; this.stopped = false;
    this.reader = port.readable.getReader();
    this.writer = port.writable.getWriter();
    this.answers = []; this.waiting = null; this.gone = false;
    this.pump = this.#pump();
  }

  // Whole lines as they come. Anything that is not exactly an answer is the handheld's own
  // talk (counts of this and that) and is passed over.
  async #pump() {
    const decoder = new TextDecoder('latin1');
    let held = '';
    try {
      for (;;) {
        const { value, done } = await this.reader.read();
        if (done) break;
        held += decoder.decode(value, { stream: true });
        for (let end; (end = held.indexOf('\n')) >= 0;) {
          const found = ANSWER.exec(held.slice(0, end).replace(/\r/g, ''));
          held = held.slice(end + 1);
          if (!found) { this.otherLines++; continue; }
          this.answers.push({ ok: found[1] === '1', at: Number(found[2]), why: found[3] });
          if (this.waiting) { this.waiting(); this.waiting = null; }
        }
        if (held.length > 4096) held = held.slice(-1024);     // Never a line end: not ours, and not kept.
      }
    } catch { /* The port went away: from here on, silence. */ }
    this.gone = true;
    if (this.waiting) { this.waiting(); this.waiting = null; }
  }
  // The next answer, or null when `ms` have gone by.
  async #answer(ms) {
    if (this.stopped) throw new Stopped();
    if (!this.answers.length && !this.gone) {
      let timer;
      await Promise.race([new Promise(done => { this.waiting = done; }), new Promise(done => { timer = setTimeout(done, ms); })]);
      clearTimeout(timer); this.waiting = null;
    } else if (!this.answers.length) await pause(Math.min(ms, 50));
    if (this.stopped) throw new Stopped();
    return this.answers.shift() ?? null;
  }
  // End whatever is waiting, now: send(), hello() and ask() reject with a Stopped.
  stop() {
    this.stopped = true;
    if (this.waiting) { this.waiting(); this.waiting = null; }
  }
  // After a stop: have the handheld drop what it had taken, so its card is as it was.
  async drop() {
    this.stopped = false;
    for (let tries = 0; tries < 3; tries++) {
      const answer = await this.ask('x');
      if (answer && (answer.why === 'stopped' || answer.why === 'idle')) return true;
    }
    return false;
  }
  // Send a line; the first answer, or null. What was waiting before it is stale and dropped.
  async ask(body, ms = this.answerMs) {
    if (this.stopped) throw new Stopped();
    this.answers.length = 0;
    try { await this.writer.write(new TextEncoder().encode(frame(body))); } catch { return null; }
    return this.#answer(ms);
  }
  // Wait for a handheld that answers: opening the port has just restarted it.
  async hello(ms = 60000) {
    for (const until = Date.now() + ms; Date.now() < until;) {
      const answer = await this.ask('?', 1000);
      if (answer) return answer;
    }
    throw new Silent('Nothing on this port answers. Is it a 3.5" handheld with this in its build?');
  }
  async #begin(name, bytes) {
    const body = `b ${name} ${bytes.length} ${await sha256(bytes)}`;
    const until = Date.now() + this.readyMs;
    for (let quiet = 0; ;) {
      const answer = await this.ask(body);
      if (!answer) { this.unanswered++; if (++quiet >= this.tries) throw new Silent('No answer to begin.'); continue; }
      if (answer.ok && answer.why === 'go') return answer.at;
      if (answer.ok) continue;                                 // Left over from the file before.
      if (LATER.has(answer.why) && Date.now() < until) { this.later?.(answer.why); await pause(this.laterMs); continue; }   // The card is mounting, or the makers' names are being read.
      if (AGAIN.has(answer.why)) { this.refused++; if (++quiet >= this.tries) throw new Refused(answer.why, answer.at); continue; }
      throw new Refused(answer.why, answer.at);
    }
  }
  async #whyDropped() {
    const answer = await this.ask('?');
    return answer && !answer.ok ? answer.why : 'idle';
  }
  // The whole of one file: `bytes` is a Uint8Array. `progress(at, of)` is called as it goes.
  async send(name, bytes, progress) {
    check(name, bytes.length);
    const began = Date.now();
    const resumedAt = await this.#begin(name, bytes);
    let at = resumedAt, stuck = 0;
    for (;;) {
      while (at < bytes.length) {
        const answer = await this.ask(`d ${at} ${base64(bytes.subarray(at, at + this.piece))}`);
        if (!answer) {
          this.unanswered++;
          if (++stuck >= this.tries) throw new Silent(`No answer at ${at} of ${bytes.length}.`);
          continue;
        }
        if ((answer.why === 'go' || answer.why === 'order') && answer.at <= bytes.length) {
          // Where the next piece starts, by the handheld's count.
          if (answer.at !== at || answer.ok) stuck = 0;
          at = answer.at;
        } else if (AGAIN.has(answer.why)) {
          this.refused++;
          if (++stuck >= this.tries) throw new Refused(answer.why, at);
        } else if (answer.why === 'idle') throw new Refused(await this.#whyDropped(), at);
        else if (!answer.ok) throw new Refused(answer.why, answer.at);
        else if (++stuck >= this.tries) throw new Silent(`No sense at ${at} of ${bytes.length}.`);   // A word left over from before: asked again, but not for ever.
        progress?.(at, bytes.length);
      }
      // Every byte is there by the handheld's count. It reads the file back before it says done.
      const until = Date.now() + this.endMs;
      let answer = await this.ask('e'), short = false;
      for (;;) {
        if (!answer) {
          if (Date.now() >= until) throw new Silent('No word after end.');
          answer = await this.ask('?', 3000);
          continue;
        }
        if (answer.ok && answer.why === 'done' && answer.at === bytes.length) {
          return { bytes: bytes.length, seconds: (Date.now() - began) / 1000, resumedAt, unanswered: this.unanswered, refused: this.refused };
        }
        if (!answer.ok && answer.why === 'short') { at = answer.at; short = true; break; }   // It has fewer than was sent: on from where it stands.
        if (!answer.ok && AGAIN.has(answer.why)) { this.refused++; answer = await this.ask('e'); continue; }
        if (!answer.ok && answer.why === 'idle') throw new Refused(await this.#whyDropped(), answer.at);
        if (!answer.ok) throw new Refused(answer.why, answer.at);
        answer = await this.#answer(3000);                     // Checking, or a word left over: the verdict is still to come.
      }
      if (short && at >= bytes.length) throw new Refused('short', at);
    }
  }
  // Give the port's streams back. The port itself is the caller's to close.
  async close() {
    try { await this.reader.cancel(); } catch { /* already gone */ }
    await this.pump;
    try { this.reader.releaseLock(); } catch { /* already released */ }
    try { this.writer.releaseLock(); } catch { /* already released */ }
  }
}
