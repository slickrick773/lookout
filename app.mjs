// SPDX-License-Identifier: MIT
// The page: connect, say which board it is, save, write, read back; and, for a
// running handheld, put the card's files on its card through the cable. Everything
// happens between this browser and the board; nothing read from the board is
// sent anywhere. The connect and catch steps are the ESP32-C5-BSP web doctor's.
import { Transport } from './vendor/esptool-js-0.7.0.js';
import { Rom, reach, restart, writeAndVerify, ESPRESSIF, BRIDGE } from './rom.mjs';
import * as F from './flasher.mjs';
import { md5 } from './md5.mjs';
import { CARD_BOARDS, CardStep, FAST, cardOf, describe } from './card_step.mjs';
import { PairStep } from './pair_step.mjs';

const $ = id => document.getElementById(id);
const pause = ms => new Promise(done => setTimeout(done, ms));
let port = null, transport = null, loader = null, facts = null, board = null, plan = null, busy = false;
const plans = {};   // kind -> checked plan, fetched once
let moved = '';        // Said when the folder serves another pack than the one loaded.
let asked = 0;         // Counts the packs asked for: an answer to an earlier choice is dropped.
let bench = false;     // A folder still being worked on says so in its index; a release does not.
// The card step. Without card files in the folder none of this is used, and the page is as it was before.
let cardInFolder = null;       // What the folder's index says of the card pack its handheld packs carry, or null.
let cardRun = null;            // The step, while it runs.
let cardPort = null;           // The port a handheld was last read, written or answered on: asked first, without the list.
let cardDoneOn = null;         // Which port and pack the files below went to.
let pairRun = null;            // Pairing, while it runs.
let pairAsk = false;           // A board with a screen was just written: the page asks whether others are paired.
let pairPorts = 0;             // Boards this browser has been allowed to use and still sees.
const cardDone = new Set();    // Files a run that did not finish put on the card: the next press carries on after them.

function say(text) { $('status').textContent = text; }
function show(id, text) { $(id).textContent = text; $(id).hidden = !text; }
function log(text) { $('log').textContent = ($('log').textContent + text + '\n').slice(-20000); }
function bar(done, total) { $('progress').value = total ? Math.round(100 * done / total) : 0; }
const hex = n => '0x' + n.toString(16);

function controls() {
  const able = 'serial' in navigator && window.isSecureContext, confirmed = board && F.tailMatches($('confirm').value, board.tail);
  $('connect').disabled = !able || busy;
  $('confirm').disabled = busy || !board;
  const sized = board && plan ? F.flashProblem(plan, facts.flashBytes) : '', fits = board && plan && !sized, against = board && plan ? F.chipProblem(plan.kind, facts.chip) || F.kindProblem(plan.kind, board.tail) : '';
  const layoutOk = board && plan && (board.sameTable(plan) || $('newlayout').checked);
  // The chip cannot say which board it is soldered to: the owner says, for this pack and this connection.
  $('thiskindline').hidden = !(board && plan);
  $('thiskindtext').textContent = plan ? `The board in front of me is a ${F.KIND_NAMES[plan.kind]}.` : '';
  $('thiskind').disabled = busy;
  const kindOk = board && plan && $('thiskind').checked;
  const carries = board && plan ? board.family : '';
  $('carries').textContent = carries && carries !== F.familyOf(plan.kind)
    ? `What is on this board now is laid out as a ${carries}'s. The pack is for a ${F.KIND_NAMES[plan.kind]}. Look at the board before going on.` : '';
  $('kind').disabled = busy;
  $('newlayoutline').hidden = !(board && plan && !board.sameTable(plan));
  $('against').textContent = !board || !plan ? '' : against || sized;
  $('write').disabled = busy || !loader || !plan || !confirmed || !fits || !!against || !layoutOk || !kindOk || !!moved;
  $('restore').disabled = busy || !loader || !confirmed || !$('saved').files.length;
  $('saved').disabled = $('unchecked').disabled = busy || !loader;
  $('confirmed').textContent = !board ? '' : confirmed ? 'Matches this board.' : 'Type the last three bytes shown above.';
  // Which pack Write would put on the board, large, and a warning for an old one. Neither changes what Write does.
  const said = F.packFacts(plan, Date.now(), bench);
  show('packcommit', plan ? `pack ${said.commit || 'with no commit'}${plan.nodeBuild ? `, node build ${plan.nodeBuild}` : ''}` : '');
  show('packwhen', said.when);
  show('packwarn', [moved, said.warning].filter(Boolean).join(' '));
  $('cardput').disabled = !able || busy || !cardInFolder;
  $('cardstop').hidden = !cardRun;
  $('pairadd').disabled = !able || busy;
  $('pairgo').disabled = !able || busy || pairPorts < 2;
  $('pairstop').hidden = !pairRun;
  $('askpaired').hidden = !pairAsk || busy;
}

// The pack ages while the page is open, and the folder may be assembled again under it.
async function lookAgain() {
  if (busy || !plan) return;
  const loaded = plan;
  try {
    const answer = await fetch(new URL(`packs/${loaded.kind}/plan.json`, location.href), { cache: 'no-store' });
    if (answer.ok && plan === loaded && !busy) moved = F.packChanged(loaded, await answer.json());
  } catch { /* the server is not answering: nothing new to say */ }
  if (!busy) controls();
}

async function letGo() {
  if (transport) { try { await transport.disconnect(); } catch { /* already gone */ } }
  transport = loader = null;
}

const GONE = 'The board went away and the browser cannot tell which one came back. Connect again and choose it.';
const granted = async () => (await navigator.serial.getPorts()).filter(p => [ESPRESSIF, BRIDGE].includes(p.getInfo().usbVendorId));

// Reach the chip, trying again for a while: a board that restarts over and over
// is only on USB for a moment at a time. Only the board that was chosen is tried.
async function catchChip(first, seconds = 30) {
  const until = Date.now() + seconds * 1000;
  let candidate = first, problem = Error('no board appeared'), goneSince = 0;
  while (Date.now() < until) {
    if (!candidate) {
      candidate = F.nextPort(first, await granted());
      // Gone for five seconds: it is not coming back as the port that was chosen.
      if (!candidate) { goneSince ||= Date.now(); if (Date.now() - goneSince > 5000) throw Error(GONE); await pause(50); continue; }
      goneSince = 0;
    }
    try {
      port = candidate;
      transport = new Transport(port);
      loader = new Rom({ transport, baudrate: 115200, romBaudrate: 115200, terminal: { clean() {}, write: log, writeLine: log } });
      facts = await reach(loader, 2);
      return;
    } catch (why) {
      problem = why;
      log(String(why?.message || why));
      await letGo();
      if (/not a chip Lookout runs on|locked/.test(why?.message || '')) throw why;
      candidate = null;
      await pause(100);
      say('The board comes and goes. Still trying to catch it…');
    }
  }
  throw problem;
}

// What is on the board now: its table, each program slot's head, the start-up choice.
async function readBoard() {
  const tableRaw = await loader.readFlashSlow(F.TABLE_AT, F.TABLE_SIZE, bar);
  const table = F.parseTable(tableRaw), lines = [];
  lines.push('partitions:  ' + (table ? table.map(p => `${p.label} ${hex(p.offset)}`).join(', ') : 'MISSING or damaged'));
  const ota = F.findPart(table, 'otadata');
  const slot = ota ? F.chosenSlot(await loader.readFlashSlow(ota.offset, 0x1020)) : null;
  for (const [i, part] of F.appsIn(table).entries()) {
    const said = F.describeApp(await loader.readFlashSlow(part.offset, 0x100));
    const runs = (slot === null ? i === 0 : slot === i) ? '  <- starts' : '';
    lines.push(`${part.label.padEnd(12)} ${hex(part.offset)}: ${said ? 'a program' + (said.built ? ', built ' + said.built : '') : 'none'}${runs}`);
  }
  return lines;
}

$('connect').onclick = async () => {
  pairAsk = false; busy = true; board = null; $('confirm').value = ''; $('thiskind').checked = $('newlayout').checked = $('unchecked').checked = false; controls();
  $('log').textContent = ''; show('report', ''); show('tail', 'CONNECT FIRST'); show('who', ''); $('thisboard').textContent = 'connect first'; bar(0, 1);
  try {
    await letGo();
    say('Choose the board in the list. It is called "USB JTAG/serial debug unit"; the 4.3" handheld is called "USB Single Serial".');
    let picked;
    try { picked = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF }, { usbVendorId: BRIDGE }] }); }
    catch (problem) { if (problem?.name === 'NotFoundError') { say('No board was chosen.'); return; } throw problem; }
    say('Asking the chip…');
    await catchChip(picked);
    const tail = F.tailOf(facts.address);
    const flashId = await loader.readFlashId();
    const tableNow = await loader.readFlashSlow(F.TABLE_AT, F.TABLE_SIZE);
    board = { tail, sameTable: p => F.sameTable(tableNow, p.parts[1].data), family: F.layoutFamily(tableNow) };
    cardPort = Object.keys(CARD_BOARDS).some(kind => board.family === F.familyOf(kind)) ? port : null;
    show('tail', tail || 'address not read'); $('thisboard').textContent = tail || 'not read';
    show('who', F.nameOf(tail));
    say('Reading what is on the board…');
    const lines = [`chip:        ${facts.chip}`, `flash:       ${facts.flash} (${F.describeFlashId(flashId)})`, `address:     ends ${tail}`, ...await readBoard()];
    show('report', lines.join('\n'));
    log(`flash id 0x${(flashId >>> 0).toString(16)}`);
    say('Read. Check the address above is the board in front of you, then type its last three bytes below.');
  } catch (problem) {
    await letGo(); board = null;
    show('tail', 'CONNECT FIRST'); show('who', ''); $('thisboard').textContent = 'connect first';
    say(`Stopped: ${problem.message}`);
    log(String(problem?.stack || problem));
  } finally { busy = false; controls(); }
};

async function sha256(data) {
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', data));
  return Array.from(digest, b => b.toString(16).padStart(2, '0')).join('');
}

async function fetchPlan(kind) {
  const base = new URL(`packs/${kind}/`, location.href);
  const answer = await fetch(new URL('plan.json', base), { cache: 'no-store' });
  if (!answer.ok) throw Error(`No ${kind} pack is in this folder.`);
  const got = F.validatePlan(await answer.json());
  if (got.kind !== kind) throw Error('The pack in that folder is for another board.');
  for (const p of got.parts) {
    const piece = await fetch(new URL(p.file, base), { cache: 'no-store' });
    if (!piece.ok) throw Error(`${p.file} could not be fetched.`);
    p.data = new Uint8Array(await piece.arrayBuffer());
    if (p.data.length !== p.bytes || await sha256(p.data) !== p.sha256) throw Error(`${p.file} does not match its plan. Nothing was written.`);
  }
  return F.checkPieces(got);
}

function saveFile(name, bytes) {
  const link = document.createElement('a');
  link.href = URL.createObjectURL(new Blob([bytes], { type: 'application/octet-stream' }));
  link.download = name;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 60000);
}

// The board on the port must still be the one confirmed: boards get swapped on the same port.
async function sameBoard() {
  const current = F.wholeAddress(await loader.chip.readMac(loader));
  if (!current || current !== F.wholeAddress(facts.address)) throw Error('Board changed. Nothing was written. Connect again.');
  const now = F.tailOf(current);
  if (now !== board.tail || !F.tailMatches($('confirm').value, now))
    throw Error(`The board now answers as ${now || 'nothing'}, not ${board.tail}. Nothing was written. Connect again.`);
}

async function saveFirst64k() {
  say('Saving the board\'s first 64 KB as it is now (bootloader, table, saved settings, start-up choice)…');
  const before = await loader.readFlashSlow(0, F.SAVE_SIZE, bar);
  if (!before) throw Error('The first 64 KB could not be read to save it. Nothing was written.');
  saveFile(F.backupName(plan?.kind || 'board', new Date()), await F.markSaved(before, board.tail, facts.address));
  log(`saved first 64 KB, md5 ${md5(before)}`);
}

async function writeThese(pieces) {
  say('Writing. Keep the board connected.');
  await writeAndVerify(loader, pieces, (index, written, total) => {
    bar(index + written / total, pieces.length);
    say(`Writing ${pieces[index].file} (${index + 1} of ${pieces.length}): ${Math.floor(100 * written / total)} %`);
  });
  bar(1, 1);
  for (const p of pieces) log(`${p.file} at ${hex(p.offset)}: ${p.bytes} bytes, read back md5 ${p.md5}`);
}

// The pack about to be written must still be the one the folder serves.
async function samePack() {
  let served = null;
  try {
    const answer = await fetch(new URL(`packs/${plan.kind}/plan.json`, location.href), { cache: 'no-store' });
    if (answer.ok) served = await answer.json();
  } catch { /* the server is gone: packChanged says so, and nothing is written */ }
  moved = F.packChanged(plan, served);
  if (moved) throw Error(moved + ' Nothing was written.');
}

$('write').onclick = async () => {
  busy = true; controls();
  try {
    if (!$('thiskind').checked) throw Error('Say which board this is first. Nothing was written.');
    await samePack();
    await sameBoard();
    await saveFirst64k();
    // Saving took a while and put a file dialog in the way: the folder and the board are asked again, last thing.
    await samePack();
    await sameBoard();
    await writeThese(plan.parts);
    say('Written and read back correctly. Reading the board again…');
    show('report', [`chip:        ${facts.chip}`, `flash:       ${facts.flash}`, `address:     ends ${board.tail}`, ...await readBoard()].join('\n'));
    const started = await restart(loader);
    await letGo();
    cardPort = Object.hasOwn(CARD_BOARDS, plan.kind) ? port : null;
    pairAsk = F.hasScreen(plan.kind);      // The question is under what is said here, once the write is over.
    say(`Done: ${F.KIND_NAMES[plan.kind]} ${plan.commit.slice(0, 7)}${plan.nodeBuild ? ', node build ' + plan.nodeBuild : ''} written to ${board.tail}, every piece read back by MD5. ${started ? 'The board is starting.' : 'Press RST on the board once to start it.'}`
      + (cardInFolder && plan.card ? ' Then step 3 puts the card\'s files on.' : ''));
  } catch (problem) {
    say(`Stopped: ${problem.message}`);
    log(String(problem?.stack || problem));
  } finally { busy = false; controls(); }
};

$('restore').onclick = async () => {
  busy = true; controls();
  try {
    const file = $('saved').files[0];
    const saved = new Uint8Array(await file.arrayBuffer());
    const from = F.tailInSaved(saved) || F.tailInBackupName(file.name);
    if (from !== board.tail) throw Error(`That file was saved from ${from || 'a board it does not name'}, not ${board.tail}. Nothing was written.`);
    const check = await F.savedCheck(saved, facts.address);
    if (check === 'bad') throw Error('That file is not as this page saved it from this board: it was changed since, or it came from another board whose address ends the same. Nothing was written.');
    if (check === 'none' && !$('unchecked').checked) throw Error('That file has no check inside it (it was saved before 2026-12-19), so the page cannot tell that it is whole or that it came from this board. Tick the box under the file to restore it unchecked. Nothing was written.');
    log(check === 'good' ? 'the saved file carries this board\'s check and passes it' : 'the saved file carries no check; restored unchecked on the owner\'s word');
    const piece = F.restorePiece(saved);
    piece.md5 = md5(piece.data);
    await sameBoard();
    await saveFirst64k();
    await sameBoard();
    await writeThese([piece]);
    await letGo();
    say(`Restored ${hex(piece.offset)} to ${hex(F.SAVE_SIZE)} on ${board.tail} from ${file.name}, saved settings included, read back by MD5. Press RST on the board once.`);
  } catch (problem) {
    say(`Stopped: ${problem.message}`);
    log(String(problem?.stack || problem));
  } finally { busy = false; controls(); }
};

async function choose() {
  const kind = $('kind').value, mine = ++asked;
  plan = null; moved = ''; $('newlayout').checked = $('thiskind').checked = false;
  if (!kind) { show('pack', ''); controls(); return; }
  show('pack', 'Fetching and checking…'); controls();
  try {
    const got = plans[kind] ||= await fetchPlan(kind);
    if (mine !== asked) return;                        // Another pack was chosen while this one was on its way.
    plan = got;
    show('pack', [`commit:      ${plan.commit.slice(0, 7)}${plan.nodeBuild ? `   node build ${plan.nodeBuild}` : ''}`,
      ...plan.parts.map(p => `${p.file.padEnd(15)} ${hex(p.offset).padEnd(9)} ${p.bytes} bytes`),
      plan.nvs ? `not written: saved settings at ${hex(plan.nvs.offset)}, ${plan.nvs.size} bytes` : ''].filter(Boolean).join('\n'));
  } catch (problem) { if (mine !== asked) return; show('pack', `Not usable: ${problem.message}`); plan = null; }
  controls();
}

$('confirm').oninput = $('saved').onchange = $('newlayout').onchange = $('thiskind').onchange = controls;
// A board unplugged between Connect and Write is no longer the board that was read.
if ('serial' in navigator) navigator.serial.addEventListener('disconnect', async gone => {
  if (busy || gone.target !== port) return;
  await letGo(); board = null; $('confirm').value = ''; $('thiskind').checked = false;
  show('tail', 'CONNECT FIRST'); show('who', ''); $('thisboard').textContent = 'connect first';
  // A handheld just written goes away for a moment when RST is pressed: that is not the end of what can be done with it.
  say(cardInFolder && cardPort === port ? 'The board restarted or was unplugged. To write it, connect again. To put the card\'s files on, go to step 3 once its screen is up.'
    : 'The board was unplugged. Connect again.'); controls();
});

// ---- The card's files, through the cable, to a handheld that is running Lookout (card_step.mjs).
const megabytes = bytes => (bytes / (1 << 20)).toFixed(1) + ' MB';
function cardList(card, marks) {
  show('cardlist', card.files.map(f => `${f.file.padEnd(19)} ${String(f.bytes).padStart(8)}  ${(marks[f.file] || '').padEnd(12)} ${describe(f)}`).join('\n'));
}

$('cardput').onclick = async () => {
  const tell = text => { $('cardstatus').textContent = text; };
  busy = true; controls(); $('cardprogress').hidden = false; $('cardprogress').value = 0;
  try {
    // The board: the handheld this page last dealt with, while the browser still shows it; otherwise chosen from the list.
    let chosen = cardPort && (await granted()).includes(cardPort) ? cardPort : null;
    if (!chosen) {
      tell('Choose your handheld in the list. The 3.5" one is called "USB JTAG/serial debug unit", the 4.3" one "USB Single Serial".');
      try { chosen = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF }, { usbVendorId: BRIDGE }] }); }
      catch (problem) { if (problem?.name === 'NotFoundError') { tell('No board was chosen.'); return; } throw problem; }
    }
    // The chip's loader, if Connect left it on this port, lets go: what was read of the board no longer holds.
    if (loader && port === chosen) {
      await letGo(); board = null; $('confirm').value = ''; $('thiskind').checked = false;
      show('tail', 'CONNECT FIRST'); show('who', ''); $('thisboard').textContent = 'connect first';
      say('The port went to step 3. Connect again before writing.');
    }
    // What the folder serves now, asked afresh and checked: each file is fetched and compared before one is sent.
    // The 4.3" handheld's cable is a bridge chip's; the 3.5" one's is the ESP32's own.
    const kind = chosen.getInfo().usbVendorId === BRIDGE ? 'manager43' : 'handheld';
    const base = new URL(`packs/${kind}/`, location.href);
    const answer = await fetch(new URL('plan.json', base), { cache: 'no-store' });
    if (!answer.ok) throw Error(`This folder has no ${CARD_BOARDS[kind]} pack.`);
    const card = cardOf(F.validatePlan(await answer.json()));
    if (!card) throw Error(`This folder carries no card files for the ${CARD_BOARDS[kind]}. Use a card reader.`);
    const where = `${kind} ${card.pack} ${card.files.map(f => f.sha256.slice(0, 8)).join('')}`;
    if (cardDoneOn?.port !== chosen || cardDoneOn?.where !== where) cardDone.clear();
    cardDoneOn = { port: chosen, where };
    let goneSince = 0;
    const link = {
      fast: kind === 'manager43' ? FAST : 0,
      async open(baudRate = 115200) {
        // Only the port that was chosen: a port cannot say which board it is.
        if (!(await granted()).includes(chosen)) { goneSince ||= Date.now(); throw Object.assign(Error('not shown'), { final: Date.now() - goneSince > 5000 }); }
        goneSince = 0;
        await chosen.open({ baudRate });
        // Without these two lines raised the board's program keeps its text to itself (the board package's doctor measured it).
        try { await chosen.setSignals({ dataTerminalReady: true, requestToSend: true }); }
        catch (problem) { try { await chosen.close(); } catch { /* already closed */ } throw problem; }
        return chosen;
      },
      async close() { try { await chosen.close(); } catch { /* already closed */ } },
    };
    const marks = {};
    cardRun = new CardStep({ link, card, kind, say: tell,
      get: async name => {
        const piece = await fetch(new URL(`${card.folder}/${name}`, base), { cache: 'no-store' });
        if (!piece.ok) throw Error(`${name} could not be fetched.`);
        return new Uint8Array(await piece.arrayBuffer());
      },
      bar: (sent, total) => { $('cardprogress').value = total ? Math.round(100 * sent / total) : 0; },
      mark: (file, state) => { marks[file] = state; cardList(card, marks); } });
    controls();
    const outcome = await cardRun.run(cardDone);
    tell(outcome.text);
    log(`card step: ${outcome.why}${outcome.how ? ' ' + outcome.how : ''}${outcome.word ? ' ' + outcome.word : ''}, ${outcome.onCard} of ${outcome.of} on the card, ${Math.round(outcome.seconds)} s`
      + (outcome.ok ? `, ${outcome.unanswered} answers missed, ${outcome.refused} lines sent again` : ''));
    if (outcome.ok) cardDone.clear();
    // A board that never answered may not be the handheld: the next press asks which one.
    cardPort = outcome.why === 'unreached' ? null : chosen;
  } catch (problem) {
    tell(`Stopped: ${problem.message}`);
    log(String(problem?.stack || problem));
  } finally { cardRun = null; busy = false; controls(); }
};
$('cardstop').onclick = () => cardRun?.stop();

// ---- Pairing, through the cables of boards that are running Lookout (pair_step.mjs).
async function countPorts() {
  pairPorts = 'serial' in navigator ? (await granted()).length : 0;
  $('paircount').textContent = pairPorts ? `${pairPorts} board${pairPorts === 1 ? '' : 's'} added and plugged in.${pairPorts < 2 ? ' Pairing takes two or more.' : ''}` : 'No board added yet.';
  controls();
}
$('pairadd').onclick = async () => {
  try { await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF }, { usbVendorId: BRIDGE }] }); }
  catch (problem) { if (problem?.name !== 'NotFoundError') $('pairstatus').textContent = `Stopped: ${problem.message}`; }
  await countPorts();
};
$('pairgo').onclick = async () => {
  const tell = text => { $('pairstatus').textContent = text; };
  busy = true; controls(); show('pairlist', '');
  try {
    // The chip's loader, if Connect left it on a port, lets go: what was read of that board no longer holds.
    if (loader) {
      await letGo(); board = null; $('confirm').value = ''; $('thiskind').checked = false;
      show('tail', 'CONNECT FIRST'); show('who', ''); $('thisboard').textContent = 'connect first';
      say('The port went to step 4. Connect again before writing.');
    }
    pairRun = new PairStep({ say: tell, list: lines => show('pairlist', lines.join('\n')) });
    controls();
    const outcome = await pairRun.run((await granted()).map((chosen, i) => ({ name: `Board ${i + 1}`, port: chosen })));
    tell(outcome.text);
    log(`pairing: ${outcome.why}, ${outcome.paired} of ${outcome.of}`);      // Counts: no key and no digits.
  } catch (problem) {
    tell(`Stopped: ${problem.message}`);
    log(String(problem?.stack || problem));
  } finally { pairRun = null; busy = false; await countPorts(); }
};
$('pairstop').onclick = () => pairRun?.stop();
// Asked after a board with a screen is written: without the key the others have, it finds none of them, and nothing but this page says so first.
$('askyes').onclick = async () => {
  pairAsk = false;
  await countPorts();
  $('pairstatus').textContent = 'The board just written is on the list. Plug in one that already has the key, a handheld of either size, and press Add a board for it. Once both screens are up, press Pair. Do not press NEW KEY.';
  $('pairstep').scrollIntoView({ behavior: 'smooth' });
};
$('askno').onclick = () => {
  pairAsk = false; controls();
  say('Done. To check: on your other handheld, SETTINGS, NODES + PHONE, PAIRING. If KEY shows six digits, pair this one too, in step 4. If it says NONE, step 4 can wait.');
};
if ('serial' in navigator) for (const change of ['connect', 'disconnect']) navigator.serial.addEventListener(change, () => { if (!busy) countPorts(); });
$('kind').onchange = choose;
setInterval(lookAgain, 30000);
window.addEventListener('focus', lookAgain);

(async () => {
  if (!('serial' in navigator) || !window.isSecureContext) { say('This page needs desktop Chrome or Edge, over https or from 127.0.0.1.'); controls(); return; }
  try {
    const index = await (await fetch('packs/index.json', { cache: 'no-store' })).json();
    for (const kind of index.packs.filter(k => F.KINDS.includes(k)))
      $('kind').add(new Option(F.KIND_NAMES[kind], kind));
    bench = index.bench === true;
    // The card pack the handhelds' packs carry, if they carry one: then step 3 has something to put on a card.
    const carried = index.card;
    if (Object.keys(CARD_BOARDS).some(kind => index.packs.includes(kind)) && carried && typeof carried.pack === 'string' && Number.isInteger(carried.files) && Number.isInteger(carried.bytes)) {
      cardInFolder = carried;
      $('cardnote').textContent = `In this folder: ${carried.pack.slice(0, 60)}, ${carried.files} files, ${megabytes(carried.bytes)}.`;
    }
    // Such a folder may carry a list of its own boards; nothing else asks for one.
    if (bench) await fetch('bench_boards.json').then(got => got.ok ? got.json() : null).then(table => F.know(table)).catch(() => {});
  } catch { show('pack', 'No packs in this folder.'); }
  await countPorts();
  controls();
})();
