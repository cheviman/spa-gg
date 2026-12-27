// ggrun.mjs — Runs the HTMLGEAR Game Gear emulator headless for debugging/testing.
// Usage: node tools/ggrun.mjs ROM [--frames N] [--script FILE] [--png-every K]
//        [--png-dir DIR] [--cycles FILE] [--idle PC,...] [--watch FIRST LAST FILE]
//        [--cart-ram FILE] [--ram FILE] [--stop-when ADDR] [--watch-cart FIRST LAST FILE]
//        [--cart-writes FIRST LAST FILE] [--htmlgear PATH]
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import zlib from 'node:zlib';

// ── Argument parsing ──────────────────────────────────────────────────────────
const args = process.argv.slice(2);
if (args.length === 0) {
  console.error('Usage: node tools/ggrun.mjs ROM [--frames N] [--script FILE] [--png-every K] [--png-dir DIR] [--cycles FILE] [--idle PC,...] [--watch FIRST LAST FILE] [--vram F FILE] [--vdp FILE] [--trace PC,... FILE] [--cart-ram FILE] [--ram FILE] [--stop-when ADDR] [--watch-cart FIRST LAST FILE] [--cart-writes FIRST LAST FILE] [--htmlgear PATH]');
  process.exit(1);
}

let romPath = null;
let maxFrames = 600;
let scriptFile = null;
let pngEvery = 0;
const pngFrom = parseInt(process.env.GGRUN_PNG_FROM || '0', 10);   // (no PNGs before this frame)
let pngDir = '.';
let cyclesFile = null;
let idleSet = new Set();
let watchFirst = null, watchLast = null, watchFile = null;
let htmlgearPath = 'D:/vs-cheviman/htmlgear/index.html';
let vramFrame = -1, vramFile = null;
let vdpFile = null;
let psgFile = null, wavFile = null;   // --psg FILE: a line 'frame byte...' of what the PSG was sent (sXX: the stereo register); --wav FILE: its sound
let tracePcs = null, traceFile = null;
let cartRamFrom = null;       // --cart-ram-from FILE: the cartridge's RAM (a --cart-ram's) as the console is turned on
let cartRamFile = null;       // --cart-ram FILE: the cartridge's 32 KB of RAM (both banks) after the last frame
let ramFile = null;           // --ram FILE: the system's 8 KB of RAM (C000-DFFF) after the last frame
let stopWhen = null;
let lowestStackFile = null;
// --watch-cart FIRST LAST FILE: as --watch, the cartridge's RAM by its offset (0000-7FFF, bank 1 from 4000), whatever is paged
let watchCartFirst = null, watchCartLast = null, watchCartStream = null;
// --cart-writes FIRST LAST FILE: a line for each write to the cartridge's RAM at those offsets: the frame, the offset,
// the byte, the PC of the instruction, slot 1's bank, SP and the 8 words on the stack (the returns, for the map)
let cartWritesFirst = null, cartWritesLast = null, cartWritesStream = null;          // --stop-when ADDR: the run ends after the first frame whose byte at ADDR is not 0

for (let i = 0; i < args.length; i++) {
  const a = args[i];
  if (a === '--frames') { maxFrames = parseInt(args[++i], 10); }
  else if (a === '--script') { scriptFile = args[++i]; }
  else if (a === '--png-every') { pngEvery = parseInt(args[++i], 10); }
  else if (a === '--png-dir') { pngDir = args[++i]; }
  else if (a === '--cycles') { cyclesFile = args[++i]; }
  else if (a === '--idle') { idleSet = new Set(args[++i].split(',').map(s => parseInt(s.trim(), 16))); }
  else if (a === '--watch') {
    watchFirst = parseInt(args[++i], 16);
    watchLast = parseInt(args[++i], 16);
    watchFile = args[++i];
  }
  else if (a === '--htmlgear') { htmlgearPath = args[++i]; }
  else if (a === '--vdp') { vdpFile = args[++i]; }
  else if (a === '--psg') { psgFile = args[++i]; }
  else if (a === '--wav') { wavFile = args[++i]; }
  else if (a === '--trace') { tracePcs = new Set(args[++i].split(',').map(s => parseInt(s.trim(), 16))); traceFile = args[++i]; }
  else if (a === '--vram') { vramFrame = parseInt(args[++i], 10); vramFile = args[++i]; }
  else if (a === '--cart-ram-from') { cartRamFrom = args[++i]; }
  else if (a === '--cart-ram') { cartRamFile = args[++i]; }
  else if (a === '--ram') { ramFile = args[++i]; }
  else if (a === '--lowest-stack') { lowestStackFile = args[++i]; }
  else if (a === '--cart-writes') {
    cartWritesFirst = parseInt(args[++i], 16);
    cartWritesLast = parseInt(args[++i], 16);
    cartWritesStream = fs.createWriteStream(args[++i]);
  }
  else if (a === '--watch-cart') {
    watchCartFirst = parseInt(args[++i], 16);
    watchCartLast = parseInt(args[++i], 16);
    watchCartStream = fs.createWriteStream(args[++i]);
  }
  else if (a === '--stop-when') { stopWhen = parseInt(args[++i], 16); }
  else if (!romPath) { romPath = a; }
  else { console.error(`Unknown argument: ${a}`); process.exit(1); }
}

if (!romPath) { console.error('No ROM specified'); process.exit(1); }

// ── Load emulator from HTMLGEAR ───────────────────────────────────────────────
const htmlSrc = fs.readFileSync(htmlgearPath, 'utf-8');
const scriptStart = htmlSrc.indexOf('<script>');
if (scriptStart === -1) { console.error('No <script> tag found in htmlgear file'); process.exit(1); }
let code = htmlSrc.slice(scriptStart + '<script>'.length);

// Find the line containing ' *  6. UI - shell' and cut before it
const marker = ' *  6. UI - shell';
const markerIdx = code.indexOf(marker);
if (markerIdx === -1) { console.error('Marker not found in htmlgear file'); process.exit(1); }

// Cut at the last '/* ' before that marker line
const beforeMarker = code.slice(0, markerIdx);
const lastCommentStart = beforeMarker.lastIndexOf('/* ');
if (lastCommentStart !== -1) {
  code = beforeMarker.slice(0, lastCommentStart);
} else {
  code = beforeMarker;
}

const ctx = vm.createContext({
  console,
  Math,
  performance: { now: () => 0 },
  requestAnimationFrame: () => 0,
  cancelAnimationFrame: () => {},
  window: {}
});

const result = vm.runInContext(code + '\n;({Cartridge, Emulator, CYCLES_PER_FRAME})', ctx);
const { Cartridge, Emulator, CYCLES_PER_FRAME } = result;

// ── Create emulator ───────────────────────────────────────────────────────────
const rom = new Uint8Array(fs.readFileSync(romPath));
const emu = new Emulator(new Cartridge(rom));

// ── Wrap cpu.step for idle tracking ──────────────────────────────────────────
let stepCycles = 0;
let idleCycles = 0;
const origStep = emu.cpu.step.bind(emu.cpu);
// --trace PC,... FILE: a line 'frame line PC' each time the CPU starts an instruction at one of the PCs
const traceLines = [];
let traceFrame = 0;
let instructionPc = 0;
let lowestSp = 0x10000;              // the deepest the stack went, printed at the end, with where
let lowestAt = '';
let lowestStack = null;
const lowestTrail = process.env.GGRUN_SP_TRAIL ? [] : null;
const spJumps = process.env.GGRUN_SP_JUMPS ? [] : null;
const callers = process.env.GGRUN_CALLERS ? new Map() : null;
const callees = new Set((process.env.GGRUN_CALLEES || '').split(',').filter(Boolean).map(h => parseInt(h, 16)));
// GGRUN_INCLUSIVE=FILE (GGRUN_NOI=the .noi, GGRUN_INCLUSIVE_FROM=first frame): each function's cycles with what it
// calls (its outermost call only, for recursion), and its calls, from the .noi's entries (slot 1's bank above 3FFF):
// a call ends when SP goes above the SP at its entry (a ret, a longjmp); written at the end as JSON name: [cycles, calls]
const inclusive = process.env.GGRUN_INCLUSIVE ? new Map() : null;
const inclusiveEntries = new Map();
const inclusiveFrom = parseInt(process.env.GGRUN_INCLUSIVE_FROM || '0', 10);
const shadow = [];
const onStack = new Map();
let allCycles = 0, fromCycles = -1;
if (inclusive)
  for (const line of fs.readFileSync(process.env.GGRUN_NOI, 'utf8').split('\n')) {
    const m = /^DEF (_\S+) 0x([0-9A-Fa-f]+)/.exec(line);
    if (m) inclusiveEntries.set(parseInt(m[2], 16), m[1]);
  }
function inclusiveEnd(f) {
  const n = onStack.get(f.key) - 1;
  onStack.set(f.key, n);
  if (n === 0 && fromCycles >= 0) {
    const e = inclusive.get(f.key) || [0, 0];
    e[0] += allCycles - Math.max(f.start, fromCycles);
    inclusive.set(f.key, e);
  }
}
// GGRUN_STEPS=FILE (with GGRUN_NOI): a line for each spa step (a call of WaitSomeFrames): its number, the GG frame, the
// cycles since the start, the player's X and Y and speeds (spa's record at 6708): the same steps of two ROMs compared
const stepsFile = process.env.GGRUN_STEPS || null;
const stepLines = [];
const scriptSteps = process.env.GGRUN_SCRIPT_STEPS === '1';
const stepRams = [];                     // and FILE.ram: spa's work RAM (4000-6FFF) at each, 12 KB a step
// and FILE.sprites: what the VDP shows as sprites at each: 64 records of 34 bytes (y, x, the 32 bytes of its tile; 0s from
// the SAT's end on), then the CRAM's 64 bytes: the same steps of two ROMs show the same whatever slots their tiles are in
const stepSprites = [];
function spritesShown() {
  const out = Buffer.alloc(64 * 34 + 64), { vram, regs, cram } = emu.vdp;
  const sat = (regs[5] & 0x7E) << 7, tiles = regs[6] & 4 ? 0x2000 : 0;
  for (let i = 0; i < 64 && vram[sat + i] !== 0xD0; i++) {
    const tile = tiles + vram[sat + 0x81 + i * 2] * 32;
    out[i * 34] = vram[sat + i];
    out[i * 34 + 1] = vram[sat + 0x80 + i * 2];
    for (let k = 0; k < 32; k++) out[i * 34 + 2 + k] = vram[tile + k];
  }
  for (let k = 0; k < 64; k++) out[64 * 34 + k] = cram.length === 32 ? cram[k >> 1] >> (k & 1) * 8 : cram[k];
  return out;
}
let stepEntry = -1;
if (stepsFile) {
  const m = /^DEF _WaitSomeFrames 0x([0-9A-Fa-f]+)/m.exec(fs.readFileSync(process.env.GGRUN_NOI, 'utf8'));
  stepEntry = parseInt(m[1], 16);
}
const pcFrom = parseInt(process.env.GGRUN_PC_FROM || '0', 10);   // GGRUN_PC_CYCLES' first frame
const pcCycles = process.env.GGRUN_PC_CYCLES ? new Map() : null;   // each new low of the stack, printed at the end            // the stack's bytes at that point (--lowest-stack FILE writes them)
emu.cpu.step = function() {
  if (emu.cpu.SP < lowestSp && emu.cpu.SP >= 0xC000) {
    lowestSp = emu.cpu.SP;
    lowestAt = `frame ${traceFrame} PC ${emu.cpu.PC.toString(16).toUpperCase()} bank ${emu.bus.bank[1]}`;
    lowestStack = emu.bus.ram.slice(emu.cpu.SP & 0x1FFF, 0x1FF0);
    if (lowestTrail) lowestTrail.push(`${lowestSp.toString(16).toUpperCase()} ${lowestAt}`);
  }
  if (stepsFile && emu.cpu.PC === (stepEntry & 0xFFFF) && emu.bus.bank[1] === stepEntry >> 16) {
    stepRams.push(Buffer.from(emu.bus.cartRam.slice(0, 0x3000)));
    stepSprites.push(spritesShown());
    if (scriptSteps)
      for (const ev of frameEvents.get(stepLines.length) || [])
        if (ev.action === 'press' || ev.action === 'hold') emu.joypad.press(inputMap[ev.input]);
        else if (ev.action === 'release') emu.joypad.release(inputMap[ev.input]);
    stepLines.push(`${stepLines.length} ${traceFrame} ${allCycles} `
      + Buffer.from(emu.bus.cartRam.slice(0x2708, 0x2754)).toString('hex'));
  }
  if (tracePcs && tracePcs.has(emu.cpu.PC)) traceLines.push(`${traceFrame} ${emu.vdp.line} ${emu.cpu.PC.toString(16).toUpperCase()}`);
  const pc = emu.cpu.PC;
  instructionPc = pc;
  const spBefore = emu.cpu.SP;
  const c = origStep();
  // GGRUN_PC_CYCLES FILE: the cycles spent at each PC (slot 1's bank above 3FFF), written at the end as JSON
  // GGRUN_CALLERS=FILE (with GGRUN_CALLEES=hex,hex: fixed-code entries): each call's return address (slot 1's bank
  // above 3FFF), counted, written at the end as JSON
  if (callers && callees.has(pc)) { let ret = 0;   // the first word below SP that is not in the RAM (a pushed IX may come first)
    for (let at = emu.cpu.SP; at < emu.cpu.SP + 8; at += 2) { ret = emu.bus.rb(at & 0xFFFF) | emu.bus.rb((at + 1) & 0xFFFF) << 8; if (ret < 0xC000) break; }
    const key = `${pc.toString(16)} ${(ret < 0x4000 ? ret : emu.bus.bank[1] * 0x10000 + ret).toString(16)}`; callers.set(key, (callers.get(key) || 0) + 1); if (process.env.GGRUN_CALLERS_DEBUG && callers.size < 4 && callers.get(key) === 1) console.log(key, emu.cpu.SP.toString(16), Array.from({length: 8}, (_, i) => emu.bus.rb(emu.cpu.SP + i).toString(16)).join(" ")); }
  if (inclusive) {
    if (fromCycles < 0 && traceFrame >= inclusiveFrom) fromCycles = allCycles;
    while (shadow.length && emu.cpu.SP > shadow[shadow.length - 1].sp) inclusiveEnd(shadow.pop());
    const key = pc < 0x4000 ? pc : emu.bus.bank[1] * 0x10000 + pc;
    if (inclusiveEntries.has(key)) {
      shadow.push({ key, sp: emu.cpu.SP, start: allCycles });
      onStack.set(key, (onStack.get(key) || 0) + 1);
      if (fromCycles >= 0) { const e = inclusive.get(key) || [0, 0]; e[1]++; inclusive.set(key, e); }
    }
  }
  if (pcCycles && traceFrame >= pcFrom) { const key = pc < 0x4000 ? pc : emu.bus.bank[1] * 0x10000 + pc; pcCycles.set(key, (pcCycles.get(key) || 0) + c); }
  // GGRUN_SP_JUMPS: each instruction that moves SP by more than 64 bytes (an ld sp, a longjmp), with where
  if (spJumps && Math.abs(emu.cpu.SP - spBefore) > 64 && spJumps.length < 200)
    spJumps.push(`frame ${traceFrame} PC ${pc.toString(16).toUpperCase()} bank ${emu.bus.bank[1]} SP `
      + `${spBefore.toString(16).toUpperCase()} -> ${emu.cpu.SP.toString(16).toUpperCase()} next ${emu.cpu.PC.toString(16).toUpperCase()}`);
  stepCycles += c;
  allCycles += c;
  if (idleSet.has(pc)) idleCycles += c;
  return c;
};

if (cartRamFrom) emu.bus.cartRam.set(fs.readFileSync(cartRamFrom));

if (cartWritesStream) {
  const hex = (v, n) => v.toString(16).toUpperCase().padStart(n, '0');
  const write = emu.bus.wb.bind(emu.bus);
  emu.bus.wb = (addr, val) => {
    addr &= 0xFFFF;
    if (addr >= 0x8000 && addr < 0xC000 && emu.bus.cartRamEnabled) {
      const offset = emu.bus.cartRamBank * 0x4000 + addr - 0x8000;
      if (offset >= cartWritesFirst && offset <= cartWritesLast) {
        const sp = emu.cpu.SP;
        const stack = Array.from({ length: 8 }, (_, i) => hex(emu.bus.rw((sp + 2 * i) & 0xFFFF), 4)).join(' ');
        cartWritesStream.write(`${traceFrame} ${hex(offset, 4)} ${hex(val & 0xFF, 2)} PC ${hex(instructionPc, 4)} `
          + `bank ${emu.bus.bank[1]} SP ${hex(sp, 4)} ${stack}\n`);
      }
    }
    write(addr, val);
  };
}

// ── Script parsing ────────────────────────────────────────────────────────────
const inputMap = { up: 'up', down: 'down', left: 'left', right: 'right', a: 'b1', b: 'b2', option: 'start' };

let scriptEvents = []; // { frame, action, args }
let endFrame = Infinity;

if (scriptFile) {
  const lines = fs.readFileSync(scriptFile, 'utf-8').split('\n');
  let prevFrame = -1;
  for (const raw of lines) {
    const line = raw.trim();
    if (line === '' || line.startsWith('#')) continue;
    const parts = line.split(/\s+/);
    let frame;
    const frameStr = parts[0];
    if (frameStr.startsWith('+')) {
      frame = prevFrame + parseInt(frameStr.slice(1), 10);
    } else {
      frame = parseInt(frameStr, 10);
    }
    prevFrame = frame;
    const action = parts[1];
    if (action === 'end') {
      endFrame = frame;
      scriptEvents.push({ frame, action: 'end' });
    } else if (action === 'press') {
      const input = parts[2];
      const frames = parts[3] ? parseInt(parts[3], 10) : 4;
      scriptEvents.push({ frame, action: 'press', input, frames });
    } else if (action === 'hold') {
      const input = parts[2];
      scriptEvents.push({ frame, action: 'hold', input });
    } else if (action === 'release') {
      const input = parts[2];
      scriptEvents.push({ frame, action: 'release', input });
    } else if (action === 'poke') {
      const addr = parseInt(parts[2], 16);
      const val = parseInt(parts[3], 16);
      if (addr < 0xC000 || addr > 0xDFFF) {
        console.error(`Poke address out of range (C000-DFFF): ${line}`);
        process.exit(1);
      }
      scriptEvents.push({ frame, action: 'poke', addr, val });
    } else {
      console.error(`Unknown script action: ${line}`);
      process.exit(1);
    }
  }
}

// Build per-frame event queues
// For press: apply at frame F, release at frame F+FRAMES
const frameEvents = new Map(); // frame -> [events]

for (const ev of scriptEvents) {
  if (ev.action === 'end') continue;
  if (!frameEvents.has(ev.frame)) frameEvents.set(ev.frame, []);
  frameEvents.get(ev.frame).push(ev);
  if (ev.action === 'press') {
    const releaseFrame = ev.frame + ev.frames;
    if (!frameEvents.has(releaseFrame)) frameEvents.set(releaseFrame, []);
    frameEvents.get(releaseFrame).push({ frame: releaseFrame, action: 'release', input: ev.input });
  }
}

// ── PNG encoder ───────────────────────────────────────────────────────────────
function encodePNG(width, height, rgba) {
  // Signature
  const signature = Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]);

  // IHDR chunk
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0);
  ihdr.writeUInt32BE(height, 4);
  ihdr[8] = 8;  // bit depth
  ihdr[9] = 6;  // color type RGBA
  ihdr[10] = 0; // compression
  ihdr[11] = 0; // filter
  ihdr[12] = 0; // interlace
  const ihdrChunk = makeChunk('IHDR', ihdr);

  // IDAT: raw data with filter byte 0 per row, then deflate
  const rawData = Buffer.alloc(height * (1 + width * 4));
  for (let y = 0; y < height; y++) {
    const rowOff = y * (1 + width * 4);
    rawData[rowOff] = 0; // filter none
    for (let x = 0; x < width * 4; x++) {
      rawData[rowOff + 1 + x] = rgba[y * width * 4 + x];
    }
  }
  const compressed = zlib.deflateSync(rawData);
  const idatChunk = makeChunk('IDAT', compressed);

  // IEND
  const iendChunk = makeChunk('IEND', Buffer.alloc(0));

  return Buffer.concat([signature, ihdrChunk, idatChunk, iendChunk]);
}

function makeChunk(type, data) {
  const len = Buffer.alloc(4);
  len.writeUInt32BE(data.length, 0);
  const typeAndData = Buffer.concat([Buffer.from(type, 'ascii'), data]);
  const crc = Buffer.alloc(4);
  crc.writeUInt32BE(zlib.crc32(typeAndData) >>> 0, 0);
  return Buffer.concat([len, typeAndData, crc]);
}

// ── Main loop ─────────────────────────────────────────────────────────────────
const startTime = performance.now();
let frameCount = 0;

// Output file streams
let cyclesStream = null;
let watchStream = null;
if (cyclesFile) cyclesStream = fs.createWriteStream(cyclesFile);
if (watchFile) watchStream = fs.createWriteStream(watchFile);

const maxRunFrame = Math.min(maxFrames, endFrame);

// --vdp FILE: per frame, what the program wrote to the VDP while the screen was drawn (lines 0-191 with the display
// on): data port writes (VRAM or CRAM, lost on hardware when they come too close together) and register writes,
// with the first and the last line of each. Then the accesses that came too soon for the console (less than VDP_GAP cycles
// after the one before: a byte lost or in another place), the shortest gap and the PC of the first; the emulator takes them all.
// HTMLGEAR is not changed: its VDP's methods are wrapped here.
const VDP_GAP = 26;
let vdpStream = null;
const drawn = { data: 0, regs: 0, first: -1, last: -1, soon: 0, gap: 999, pc: 0 };
const psgLines = [], wavSamples = [];
let psgNow = [];
if (psgFile) {
  const psg = emu.psg, write = psg.write.bind(psg), sides = psg.writeStereo.bind(psg);
  psg.write = v => { psgNow.push(v.toString(16)); write(v); };
  psg.writeStereo = v => { psgNow.push('s' + v.toString(16)); sides(v); };
}
if (wavFile) emu.psg.flush = () => { for (const v of emu.psg.buffer) wavSamples.push(v); emu.psg.buffer.length = 0; };
function writeWav() {
  const out = Buffer.alloc(44 + wavSamples.length * 2);
  out.write('RIFF', 0); out.writeUInt32LE(out.length - 8, 4); out.write('WAVEfmt ', 8); out.writeUInt32LE(16, 16);
  out.writeUInt16LE(1, 20); out.writeUInt16LE(1, 22); out.writeUInt32LE(44100, 24); out.writeUInt32LE(88200, 28);
  out.writeUInt16LE(2, 32); out.writeUInt16LE(16, 34); out.write('data', 36); out.writeUInt32LE(out.length - 44, 40);
  wavSamples.forEach((v, i) => out.writeInt16LE(Math.max(-32768, Math.min(32767, Math.round(v * 32767))), 44 + i * 2));
  fs.writeFileSync(wavFile, out);
}
// GGRUN_VDP=DIR: a --vdp log there for each run of a script that does not ask for one
if (!vdpFile && process.env.GGRUN_VDP) vdpFile = path.join(process.env.GGRUN_VDP, `run_${process.pid}.vdp`);
if (vdpFile) {
  vdpStream = fs.createWriteStream(vdpFile);
  const vdp = emu.vdp;
  const inDisplay = () => vdp.line < 192 && (vdp.regs[1] & 0x40);
  const mark = () => { if (drawn.first < 0) drawn.first = vdp.line; drawn.last = vdp.line; };
  const writeData = vdp.writeData.bind(vdp);
  let lastAccess = -999, lastWrote = false;
  const access = (moves, wrote) => {            // moves: the VDP goes to VRAM; or else only its address changes, which a byte still on its way takes
    const now = emu.cpu.cycles, gap = now - lastAccess;
    if ((moves || lastWrote) && gap < VDP_GAP && inDisplay()) {
      if (!drawn.soon++) drawn.pc = emu.cpu.PC;
      if (gap < drawn.gap) drawn.gap = gap;
    }
    if (moves) { lastAccess = now; lastWrote = wrote; }
  };
  vdp.writeData = (val) => { access(true, true); if (inDisplay()) { drawn.data++; mark(); } writeData(val); };
  const readData = vdp.readData.bind(vdp);
  vdp.readData = () => { access(true, false); return readData(); };
  const writeControl = vdp.writeControl.bind(vdp);
  vdp.writeControl = (val) => {
    const before = Array.from(vdp.regs.slice(0, 11)), second = vdp.latch;
    access(second && !(val & 0xC0), false);
    writeControl(val);
    if (inDisplay() && before.some((v, i) => v !== vdp.regs[i])) { drawn.regs++; mark(); }
  };
}

while (frameCount < maxRunFrame) {
  const f = frameCount;

  // Apply events for this frame
  // GGRUN_SCRIPT_STEPS=1 (with GGRUN_STEPS): the script's numbers are spa's steps, not GG frames: two ROMs of different
  // speeds get the same keys at the same step
  const evts = scriptSteps ? null : frameEvents.get(f);
  if (evts) {
    for (const ev of evts) {
      if (ev.action === 'press' || ev.action === 'hold') {
        const mapped = inputMap[ev.input];
        if (mapped === 'power') continue; // ignored
        if (mapped) emu.joypad.press(mapped);
      } else if (ev.action === 'release') {
        const mapped = inputMap[ev.input];
        if (mapped === 'power') continue;
        if (mapped) emu.joypad.release(mapped);
      } else if (ev.action === 'poke') {
        emu.bus.wb(ev.addr, ev.val);
      }
    }
  }

  // Record cycles before frame
  const cyclesBefore = emu.cpu.cycles;
  const stepBefore = stepCycles;
  const idleBefore = idleCycles;

  // Run one frame
  traceFrame = f;
  emu.runFrame();
  if (psgFile && psgNow.length) { psgLines.push(`${f} ${psgNow.join(' ')}`); psgNow = []; }

  // Record cycles after frame
  const total = emu.cpu.cycles - cyclesBefore;
  const stepDelta = stepCycles - stepBefore;
  const idleDelta = idleCycles - idleBefore;
  const halted = total - stepDelta;
  const idle = idleDelta + halted;
  const busy = total - idle;

  // Write cycles file
  if (cyclesStream) {
    cyclesStream.write(`${f} ${total} ${busy}\n`);
  }

  if (vdpStream) {
    vdpStream.write(`${f} ${drawn.data} ${drawn.regs} ${drawn.first} ${drawn.last} ${drawn.soon} ${drawn.soon ? drawn.gap : 0} ${drawn.pc.toString(16)}\n`);
    drawn.data = drawn.regs = drawn.soon = drawn.pc = 0; drawn.first = drawn.last = -1; drawn.gap = 999;
  }

  // Write watch file
  if (watchStream) {
    let hex = '';
    for (let a = watchFirst; a <= watchLast; a++) {
      hex += emu.bus.rb(a).toString(16).toUpperCase().padStart(2, '0');
    }
    watchStream.write(`${f} ${hex}\n`);
  }

  if (watchCartStream) {
    let hex = '';
    for (let a = watchCartFirst; a <= watchCartLast; a++) {
      hex += emu.bus.cartRam[a].toString(16).toUpperCase().padStart(2, '0');
    }
    watchCartStream.write(`${f} ${hex}\n`);
  }

  // VRAM and the VDP's registers after frame index f (--vram F FILE): 16 KB, then 16 register bytes
  if (f === vramFrame) {
    fs.writeFileSync(vramFile, Buffer.concat([Buffer.from(emu.vdp.vram), Buffer.from(Array.from(emu.vdp.regs).slice(0, 16))]));
  }

  // PNG output
  if (pngEvery > 0) {
    // After running frame index f, the frame number F = f + 1
    // If F % K == 0, write the PNG
    const F = f + 1;
    if (F % pngEvery === 0 && F >= pngFrom) {
      const pngPath = path.join(pngDir, `frame_${String(F).padStart(6, '0')}.png`);
      const pngBuf = encodePNG(160, 144, emu.vdp.frame);
      fs.writeFileSync(pngPath, pngBuf);
    }
  }

  frameCount++;
  if (stopWhen !== null && emu.bus.rb(stopWhen) !== 0) break;
}

// ── End summary ───────────────────────────────────────────────────────────────
const elapsed = (performance.now() - startTime) / 1000;
console.log(`frames ${frameCount}, ${elapsed.toFixed(3)} s, PC ${emu.cpu.PC.toString(16).toUpperCase().padStart(4, '0')} `
  + `SP ${emu.cpu.SP.toString(16).toUpperCase()} bank ${emu.bus.bank[1]}, `
  + `the stack down to ${lowestSp.toString(16).toUpperCase()} (${lowestAt})`);

if (psgFile) fs.writeFileSync(psgFile, psgLines.join('\n') + '\n');
if (wavFile) writeWav();
if (cartRamFile) fs.writeFileSync(cartRamFile, Buffer.from(emu.bus.cartRam));
if (ramFile) fs.writeFileSync(ramFile, Buffer.from(Array.from({ length: 0x2000 }, (_, i) => emu.bus.rb(0xC000 + i))));
if (cyclesStream) cyclesStream.end();
if (watchStream) watchStream.end();
if (watchCartStream) watchCartStream.end();
if (cartWritesStream) cartWritesStream.end();
if (lowestTrail) console.log(lowestTrail.join('\n'));
if (spJumps) console.log(spJumps.join('\n'));
if (inclusive) {
  while (shadow.length) inclusiveEnd(shadow.pop());
  const out = { _total: [allCycles - Math.max(fromCycles, 0), 0] };
  for (const [k, v] of inclusive) out[inclusiveEntries.get(k)] = v;
  fs.writeFileSync(process.env.GGRUN_INCLUSIVE, JSON.stringify(out));
}
if (callers) fs.writeFileSync(process.env.GGRUN_CALLERS, JSON.stringify(Object.fromEntries(callers)));
if (stepsFile) { fs.writeFileSync(stepsFile, stepLines.join('\n') + '\n'); fs.writeFileSync(`${stepsFile}.ram`, Buffer.concat(stepRams));
  fs.writeFileSync(`${stepsFile}.sprites`, Buffer.concat(stepSprites)); }
if (pcCycles) fs.writeFileSync(process.env.GGRUN_PC_CYCLES, JSON.stringify(Object.fromEntries(pcCycles)));
if (lowestStackFile && lowestStack) fs.writeFileSync(lowestStackFile, Buffer.from(lowestStack));
if (vdpStream) vdpStream.end();
if (traceFile) fs.writeFileSync(traceFile, traceLines.join('\n') + '\n');