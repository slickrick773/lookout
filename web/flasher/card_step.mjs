// SPDX-License-Identifier: MIT
// The page's card step: the release's card files put on a running handheld's card through
// its cable. What is decided and said is here, with no browser and no board, so it runs under
// `node --test web/flasher/test/`. The lines themselves are card_put.mjs; the page (app.mjs)
// gives this a way to open the port, a way to fetch a file, and places to say things.
//
//   const step = new CardStep({ link, card, get, say, bar, mark });
//   const outcome = await step.run(done);     // { ok, why, text, ... }; `done` is kept for a next run
//   step.stop();                              // from a button, at any time
//
// Its tests run it against the handheld's own logic through a made-up port.
import { ALLOWED, CardPut, Refused, Silent, Stopped, WORDS } from './card_put.mjs';

const pause = ms => new Promise(done => setTimeout(done, ms));
const count = (n, word) => `${n} ${word}${n === 1 ? '' : 's'}`;

// The handhelds, by the kind of their pack, as the page names them. What is said below names the 3.5" one; named() puts the other in its place.
export const CARD_BOARDS = Object.freeze({ handheld: '3.5" handheld', manager43: '4.3" handheld' });
export const named = (text, kind) => text.replaceAll(CARD_BOARDS.handheld, CARD_BOARDS[kind]);
// The 4.3" handheld's cable is a serial line with a speed of its own: the one asked for while files go, as tools/card_send.py does.
export const FAST = 921600;

// The card part of a handheld's plan, checked before anything in it is trusted, or null when the
// plan carries none (a folder put together without a card pack). Every file is one a handheld
// takes through its cable, no larger than it takes, and named once.
export function cardOf(plan) {
  const card = plan?.card;
  if (card === undefined || card === null) return null;
  const bad = why => { throw Error('The card files in this folder are not usable: ' + why); };
  if (!Object.hasOwn(CARD_BOARDS, plan.kind)) bad('only a handheld pack carries card files');
  if (typeof card !== 'object' || !/^[A-Za-z0-9][A-Za-z0-9._-]{0,60}$/.test(card.pack || '') || card.folder !== 'card') bad('wrong shape');
  if (!Array.isArray(card.files) || !card.files.length || card.files.length > Object.keys(ALLOWED).length) bad('wrong shape');
  const seen = new Set();
  for (const f of card.files) {
    if (!f || typeof f.file !== 'string' || !Object.hasOwn(ALLOWED, f.file)) bad('a file a handheld does not take');
    if (seen.has(f.file)) bad(f.file + ' is named twice');
    if (!Number.isInteger(f.bytes) || f.bytes <= 0 || f.bytes > ALLOWED[f.file]) bad('bad size for ' + f.file);
    if (!/^[a-f0-9]{64}$/.test(f.sha256 || '')) bad('bad checksum for ' + f.file);
    seen.add(f.file);
  }
  return card;
}

// A few words for one file, for the page's list.
export function describe(f) {
  const what = typeof f.what === 'string' ? f.what.slice(0, 60) : '';
  return [what, Number.isInteger(f.build) ? `build ${f.build}` : '', Number.isInteger(f.prefixes) ? `${f.prefixes} prefixes` : ''].filter(Boolean).join(', ');
}

// How long the rest will take, from how the run has gone so far. Nothing is said in the first seconds.
export function timeLeft(sent, total, elapsedMs) {
  if (elapsedMs < 5000 || sent <= 0 || total <= sent) return '';
  const seconds = (total - sent) * (elapsedMs / sent) / 1000;
  return seconds < 60 ? 'under a minute left' : `about ${count(Math.ceil(seconds / 60), 'minute')} left`;
}

async function sha256(bytes) {
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  return Array.from(digest, b => b.toString(16).padStart(2, '0')).join('');
}

// What the page says. Short and plain: these are read by whoever holds the handheld.
export const SAYS = Object.freeze({
  asking: 'Asking the 3.5" handheld…',
  nothingYet: 'Nothing from the board yet. If it was just written, press RST on it once. Still asking…',
  talking: 'The board is talking but has not answered yet. Still asking…',
  fetching: 'Fetching the card files…',
  nocardYet: 'The 3.5" handheld finds no card. Put the card in. Still asking…',
  busyYet: 'The 3.5" handheld is busy with its card. After a start that takes about half a minute. Still asking…',
  silent: 'Nothing came from the board. If it was just written, press RST on it once, wait for its screen, and try again. Close anything else that uses the port.',
  deaf: 'A board is there but does not answer. This step needs a 3.5" handheld running the Lookout in this folder or a later one; a radio node has no card. Write the pack to the 3.5" handheld first, or use a card reader.',
  shut: 'The port could not be opened. Close anything else that uses it, or unplug the board and plug it in again. Then try again.',
  gone: 'The board went away and the browser cannot tell which one came back. Press the button again and choose it.',
});
// What goes after the handheld's own word when it ends a file.
const ADVICE = Object.freeze({
  nocard: 'Put a card in and try again.',
  card: 'The card may be full, locked or failing.',
  hash: 'The card may be failing. Try again, or use a card reader.',
  swap: 'Try again, or use a card reader.',
  quiet: 'Check the cable and try again.',
  idle: 'Try again.',
});
// Words that mean this handheld's Lookout does not know the file: it is passed over, and the rest still go.
const PASSED = new Set(['name', 'size']);

// The port could not be made to answer: .how is 'silent', 'deaf', 'shut' or 'gone'.
export class Unreached extends Error {
  constructor(how) { super(SAYS[how]); this.name = 'Unreached'; this.how = how; }
}

export class CardStep {
  // link:  { open(): the port, open, with .readable and .writable; close() }. open() may throw; an
  //        error with .final set ends the wait (the browser no longer shows the port). Where the cable
  //        is a serial line, open(baud) opens it at that speed and .fast is the speed to ask for.
  // kind:  which handheld, for what is said.
  // card:  what cardOf() gave. get(name): that file's bytes from the folder.
  // say(text), bar(sent, total), mark(file, state): the page's places. States: 'waiting',
  //        'sending', 'on the card', 'not taken'.
  // reachSeconds: how long a handheld is waited for. options: passed to CardPut.
  constructor({ link, card, get, say = () => {}, bar = () => {}, mark = () => {}, reachSeconds = 90, slice = 2000, backMs = 4000, kind = 'handheld', options = {} }) {
    Object.assign(this, { link, card, get, say: text => say(named(text, kind)), bar, mark, kind, backMs, reachSeconds, slice, options });
    this.put = null; this.stopping = false; this.held = false; this.quick = false;
  }
  // From a button. Whatever is waiting ends within a moment; run() then has the handheld drop the unfinished file.
  stop() {
    this.stopping = true;
    this.put?.stop();
  }
  #check() { if (this.stopping) throw new Stopped(); }

  // Open the port and wait for a handheld that answers. A board restarts when it is written, when
  // RST is pressed and perhaps when the port opens, and the port goes away with it: opened again until it answers.
  async #reach() {
    const until = Date.now() + this.reachSeconds * 1000;
    let opened = false, heard = 0;
    for (;;) {
      this.#check();
      let port = null;
      try { port = await this.link.open(); }
      catch (why) { if (why?.final) throw new Unreached('gone'); }
      if (port) {
        opened = this.held = true;
        const later = why => this.say(why === 'nocard' ? SAYS.nocardYet : SAYS.busyYet);
        const put = this.put = new CardPut(port, { ...this.options, later });
        if (this.stopping) put.stop();
        try {
          while (Date.now() < until && !put.gone) {
            try { await put.hello(this.slice); return put; }
            catch (why) { if (!(why instanceof Silent)) throw why; }
            this.say(heard + put.otherLines ? SAYS.talking : SAYS.nothingYet);
          }
        } catch (why) { await this.#letGo(); throw why; }
        heard += put.otherLines;
        await this.#letGo();
      }
      if (Date.now() >= until) throw new Unreached(!opened ? 'shut' : heard ? 'deaf' : 'silent');
      await pause(Math.min(300, this.slice));
    }
  }
  async #letGo() {
    const put = this.put;
    this.put = null;
    if (put && this.quick) {                            // Back to the speed everything else reads the line at.
      this.quick = false;
      put.stopped = false;
      try { await put.ask('s 115200', 1000); } catch { /* it goes back by itself */ }
    }
    if (put) await put.close();
    if (!this.held) return;                             // Let go of once: the port is the page's again.
    this.held = false;
    try { await this.link.close(); } catch { /* already closed */ }
  }
  // A faster line, where the cable is one. The browser sets a speed only as it opens a port, so it is closed and opened again.
  // Whatever goes wrong, the handheld goes back to the usual speed by itself after three seconds, and is asked for there.
  async #faster() {
    const baud = this.link.fast, usual = { ...this.options };
    if (!baud) return;
    const answer = await this.put.ask(`s ${baud}`);
    if (!answer?.ok || answer.why !== 'speed') return;
    await this.#letGo();
    let port = null;
    try { port = await this.link.open(baud); } catch { /* asked for at the usual speed below */ }
    if (port) {
      this.held = true;
      this.put = new CardPut(port, { ...usual, later: why => this.say(why === 'nocard' ? SAYS.nocardYet : SAYS.busyYet) });
      for (let tries = 0; tries < 3; tries++) {
        this.#check();
        if (await this.put.ask('?', 1000)) { this.quick = true; return; }
      }
      await this.#letGo();
    }
    for (const until = Date.now() + this.backMs; Date.now() < until;) { this.#check(); await pause(100); }
    await this.#reach();
  }
  // Every file of the pack from the folder, each the size and SHA-256 its plan says, before one is sent.
  async #fetch(wanted) {
    const files = [];
    for (const f of wanted) {
      this.#check();
      let data = null;
      try { data = await this.get(f.file); } catch { /* said below */ }
      if (!(data instanceof Uint8Array) || data.length !== f.bytes || await sha256(data) !== f.sha256)
        throw Object.assign(Error(`${f.file} could not be fetched whole from this folder. Nothing was sent.`), { files: true });
      files.push({ ...f, data });
    }
    return files;
  }

  // The whole step. `done` names files an earlier run that did not finish had put on the card:
  // they are not sent again, and the files this run finishes are added. Resolves with what happened
  // and what to say of it; rejects only for something nobody foresaw.
  async run(done = new Set()) {
    const all = this.card.files, wanted = all.filter(f => !done.has(f.file)), passed = [];
    const total = wanted.reduce((n, f) => n + f.bytes, 0), began = Date.now();
    const onCard = () => all.filter(f => done.has(f.file)).length;
    const standing = () => onCard() ? `${count(onCard(), 'file')} of ${all.length} ${onCard() === 1 ? 'is' : 'are'} on the card.` : 'Nothing on the card was changed.';
    const end = (ok, why, text, more = {}) => ({ ok, why, text: named(text, this.kind), onCard: onCard(), of: all.length, passed, seconds: (Date.now() - began) / 1000, ...more });
    let sent = 0, current = null, at = 0, stats = { unanswered: 0, refused: 0, resumed: 0 };
    for (const f of all) this.mark(f.file, done.has(f.file) ? 'on the card' : 'waiting');
    this.bar(0, total);
    try {
      this.say(SAYS.asking);
      await this.#reach();
      this.say(SAYS.fetching);
      const files = await this.#fetch(wanted);
      await this.#faster();
      const put = this.put;
      let sendingSince = Date.now(), moved = 0, saidAt = 0, saidPart = -1;
      for (const [index, f] of files.entries()) {
        this.#check();
        current = f; at = 0;
        this.mark(f.file, 'sending');
        let last = null;
        const progress = (now, of) => {
          moved += last === null ? 0 : Math.max(0, now - last);
          last = at = now;
          this.bar(sent + now, total);
          const part = Math.floor(100 * now / of);
          if (part === saidPart && Date.now() - saidAt < 1000) return;       // Thousands of pieces: the words change when there is something new.
          saidPart = part; saidAt = Date.now();
          const left = timeLeft(moved, total - (sent + now) + moved, Date.now() - sendingSince);
          this.say(now >= of ? `The 3.5" handheld is checking ${f.file} (${index + 1} of ${files.length})…`
            : `Sending ${f.file} (${index + 1} of ${files.length}): ${part} %${left ? ', ' + left : ''}. Keep the 3.5" handheld connected.`);
        };
        this.say(`Sending ${f.file} (${index + 1} of ${files.length})…`);
        try {
          const result = await put.send(f.file, f.data, progress);
          stats.resumed += result.resumedAt ? 1 : 0;
          done.add(f.file);
          this.mark(f.file, 'on the card');
        } catch (why) {
          if (!(why instanceof Refused) || !PASSED.has(why.why)) throw why;
          passed.push(f.file);                                             // An older Lookout that does not know this file: the rest still go.
          this.mark(f.file, 'not taken');
        }
        current = null;
        sent += f.bytes;
        this.bar(sent, total);
      }
      stats = { ...stats, unanswered: put.unanswered, refused: put.refused };
      const went = files.length - passed.length;
      return end(true, 'done', `Done: ${count(onCard(), 'file')} of ${this.card.pack} ${onCard() === 1 ? 'is' : 'are'} on the card, each read back and checked by the 3.5" handheld`
        + (went < wanted.length || wanted.length < all.length ? ` (${count(went, 'file')} sent now)` : '') + '.'
        + (passed.length ? ` This 3.5" handheld's Lookout does not take ${passed.join(', ')}: write the pack in this folder to it, then do this again.` : ''), stats);
    } catch (why) {
      const where = current ? { file: current.file, at, bytes: current.bytes } : {};
      if (current) this.mark(current.file, 'waiting');
      if (why instanceof Stopped) {
        let dropped = false;
        if (this.put && current) { try { dropped = await this.put.drop(); } catch { /* the port went with it */ } }
        return end(false, 'stopped', `Stopped. ${standing()}${current ? (dropped ? ` The part of ${current.file} that was sent has been dropped.` : ` The 3.5" handheld drops the part of ${current.file} it was sent after a minute.`) : ''}`
          + (wanted.length ? ' Press the button again to carry on.' : ''), where);
      }
      if (why instanceof Unreached) return end(false, 'unreached', why.message, { how: why.how });
      if (why?.files) return end(false, 'files', why.message);
      if (why instanceof Refused) {
        const word = WORDS[why.why] || `The 3.5" handheld said "${why.why}".`;
        return end(false, 'refused', `Stopped at ${current.file}: ${word}${ADVICE[why.why] ? ' ' + ADVICE[why.why] : ''} ${standing()}`, { ...where, word: why.why });
      }
      if (why instanceof Silent) {
        return end(false, 'silent', `The 3.5" handheld stopped answering${current ? ` at ${Math.floor(100 * at / current.bytes)} % of ${current.file}` : ''}. Check the cable and that it is still running. ${standing()} Press the button again to carry on.`, where);
      }
      throw why;
    } finally {
      await this.#letGo();
    }
  }
}
