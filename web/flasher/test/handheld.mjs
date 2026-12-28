// SPDX-License-Identifier: MIT
// Made-up handhelds for the card step's tests. No board and no serial port is opened.
//
// handheld(): the handheld's own logic as a program (build/card-put-device: src/card_put.h with a
// folder for a card), its two pipes dressed as a SerialPort's streams, as card_put.test.mjs has it.
// talker(): a port that prints lines and answers as a function says, for boards that are not a
// handheld with this in its build.
import { spawn } from 'node:child_process';
import { mkdtempSync, readFileSync, readdirSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

export const DEVICE = fileURLToPath(new URL('../../../build/card-put-device', import.meta.url));

// Line ends, returns, zeros and everything else.
export function madeUp(count, seed) {
  const out = new Uint8Array(count);
  let state = seed >>> 0;
  for (let i = 0; i < count; i++) {
    state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
    const pick = state >>> 24;
    out[i] = pick < 40 ? 10 : pick < 70 ? 13 : pick < 90 ? 0 : (state >>> 16) & 255;
  }
  return out;
}

// A SerialPort's two streams over a source of chunks: a reader that is cancelled ends its stream,
// and the port has a new one.
function streams(write) {
  const chunks = [];
  let wake = null, ended = false, current = null;
  const stir = () => { wake?.(); wake = null; };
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
  return { port: { get readable() { return current ??= stream(); }, writable: new WritableStream({ write }) },
    push: chunk => { chunks.push(chunk); stir(); }, end: () => { ended = true; stir(); } };
}

export function handheld(options = [], folder = mkdtempSync(join(tmpdir(), 'card-step-'))) {
  const child = spawn(DEVICE, [folder, ...options], { stdio: ['pipe', 'pipe', 'inherit'] });
  child.stdin.on('error', () => {});                           // The cable pulled: writes go nowhere.
  const sent = [];
  const s = streams(chunk => { sent.push(Buffer.from(chunk)); child.stdin.write(chunk); });
  child.stdout.on('data', chunk => s.push(new Uint8Array(chunk)));
  child.stdout.on('end', s.end);
  return { folder, port: s.port, sent, file: name => readFileSync(join(folder, name)), list: () => readdirSync(folder).sort(),
    lines: () => Buffer.concat(sent).toString('latin1').split('\n').filter(Boolean),
    stop: () => child.kill(), done: () => { child.kill(); rmSync(folder, { recursive: true, force: true }); } };
}

// `answer(body)` gives the line to say to one of ours, or nothing. `chatter`: a line of its own every so many ms.
export function talker(answer = () => null, chatter = 0) {
  let held = '';
  const s = streams(chunk => {
    held += Buffer.from(chunk).toString('latin1');
    for (let end; (end = held.indexOf('\n')) >= 0;) {
      const found = /^put (.*) [0-9a-f]{8}$/.exec(held.slice(0, end));
      held = held.slice(end + 1);
      const said = found && answer(found[1]);
      if (said) s.push(new TextEncoder().encode(said + '\n'));
    }
  });
  const timer = chatter ? setInterval(() => s.push(new TextEncoder().encode('NODE,heard=12,sent=12\n')), chatter) : null;
  return { port: s.port, done: () => { clearInterval(timer); s.end(); } };
}
