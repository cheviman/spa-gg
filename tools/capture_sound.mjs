// capture_sound.mjs - The Pocket's sound driver run on HTMLGEAR's Z80, a sound at a time, and what it writes to the T6W28:
// for each sound of the cartridge's groups, OUT/sound_ID.json: { id, group, loop, ticks: [[tone 0, 1, 2 periods, noise's
// period, noise's control, the 4 volumes left, the 4 right, noise's control written], ...] }, a line a tick of the driver
// (244.9 a second: timer 3 as RefreshZ80Timer sets it). The driver and its data are loaded as spa's LoadSoundDriver and
// LoadSoundGroup do. tools/convert_sound.py makes the Game Gear's streams of them.
// Usage: node tools/capture_sound.mjs ROM OUT [--htmlgear PATH] [--ticks N] [--ids HEX,...] [--part K/N]
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';

const [romPath, out, ...rest] = process.argv.slice(2);
const option = (name, value) => { const i = rest.indexOf(name); return i < 0 ? value : rest[i + 1]; };
const rom = fs.readFileSync(romPath);
const most = parseInt(option('--ticks', '60000'), 10);
const ids = option('--ids', '') ? new Set(option('--ids', '').split(',').map(h => parseInt(h, 16))) : null;

const page = fs.readFileSync(option('--htmlgear', 'D:/vs-cheviman/htmlgear/index.html'), 'utf-8');
let code = page.slice(page.indexOf('<script>') + 8);
code = code.slice(0, code.lastIndexOf('/* ', code.indexOf(' *  6. UI - shell')));
const { Z80 } = vm.runInContext(code + '\n;({Z80})', vm.createContext({ console, Math, performance: { now: () => 0 },
  requestAnimationFrame: () => 0, cancelAnimationFrame: () => {}, window: {} }));

// spa-decomp's names for the cartridge's places
const at = { SndDrvData: 0x3E85AE, SndDrv_InsData: 0x3E8FA3, SndDrv_CmdData: 0x3E9323, SoundGroupList: 0x3E932B, groups: 36 };
const DRIVER_SIZE = 2549;
const u8 = a => rom[a - 0x200000], u16 = a => u8(a) | u8(a + 1) << 8, u32 = a => (u16(a) | u16(a + 2) << 16) >>> 0;
const TICK = 128 * 98 / 2 / 2 * 4;         // the Z80's cycles between ticks: timer 3 at fc / 128, 98 counts, TO3 up every other one

class Driver {
  constructor() {
    this.ram = new Uint8Array(0x1000);
    this.comm = 0;
    this.state = { tone: [0, 0, 0], noisePeriod: 0, control: 0, left: [15, 15, 15, 15], right: [15, 15, 15, 15], hit: 0 };
    this.latch = [0, 0];
    this.out = 0x7000;
    const size = DRIVER_SIZE;
    this.data = size;
    this.copy(at.SndDrvData, 0, size);
    const extra = u16(at.SndDrv_CmdData);
    this.copy(at.SndDrv_CmdData + 2, size + 6, extra);
    const d = this;
    this.cpu = new Z80({
      rb: a => a < 0x1000 ? d.ram[a] : a === 0x8000 ? d.comm : 0,
      wb: (a, v) => { if (a < 0x1000) d.ram[a] = v; else if (a === 0x4000 || a === 0x4001) d.psg(a & 1, v); else if (a === 0x8000) d.comm = v; },
      rw: a => d.cpu.bus.rb(a) | d.cpu.bus.rb((a + 1) & 0xFFFF) << 8,
      ww: (a, v) => { d.cpu.bus.wb(a, v & 255); d.cpu.bus.wb((a + 1) & 0xFFFF, v >> 8); },
      inPort: () => 0, outPort: () => { d.cpu.intReq = false; },
    });
    this.cpu.PC = 0;
    this.next = TICK;
    this.run(3);
  }
  copy(from, to, count) { for (let i = 0; i < count; i++) this.ram[to + i] = u8(from + i); return to + count; }
  // The T6W28 (MAME's t6w28.cpp): 4001 the left volumes and the tones, 4000 the right volumes and the noise (its own period: tone 2's register)
  psg(side, v) {
    const s = this.state;
    let r;
    if (v & 0x80) { r = this.latch[side] = v >> 4 & 7; } else r = this.latch[side];
    const c = r >> 1;
    if (r & 1) { (side ? s.left : s.right)[c] = v & 15; return; }
    if (c === 3) { if (!side) { s.control = v & 7; s.hit = 1; } return; }
    if (side) s.tone[c] = v & 0x80 ? s.tone[c] & 0x3F0 | v & 15 : s.tone[c] & 15 | (v & 0x3F) << 4;
    else if (c === 2) s.noisePeriod = v & 0x80 ? s.noisePeriod & 0x3F0 | v & 15 : s.noisePeriod & 15 | (v & 0x3F) << 4;
  }
  // n ticks of the driver, what is written in each
  run(n, lines) {
    for (let i = 0; i < n; i++) {
      this.cpu.intReq = true;
      while (this.cpu.cycles < this.next) this.cpu.step();
      this.next += TICK;
      if (lines) {
        const s = this.state;
        lines.push([...s.tone, s.noisePeriod, s.control, ...s.left, ...s.right, s.hit]);
        s.hit = 0;
      }
    }
  }
  send(command) { this.comm = command; this.cpu.nmiReq = true; }
  // LoadSoundGroup: the sounds' numbers, in the order of the driver's commands
  load(group) {
    const list = u32(at.SoundGroupList + group * 4);
    if (!list) return null;
    this.copy(list, this.data, 6);
    let from = list + 6, count = u8(from++), to = u16(list);
    for (; count; count--, from += 2) to = this.copy(at.SndDrv_InsData + (u16(from) << 16 >> 16) * 4, to, 4);
    to = u16(list + 2);
    const sounds = [];
    for (;;) {
      let s = u32(from); from += 4;
      if (!s) break;
      const tail = u8(from++);
      sounds.push(u16(s));
      const head = u8(s + 2);
      const body = (u16(s + 3) & 0x3FFF) - head - tail;
      to = this.copy(s + 3, to, head);
      to = this.copy(from, to, tail);
      from += tail;
      to = this.copy(s + 3 + head + tail, to, body);
    }
    this.end = to;
    return sounds;
  }
}

fs.mkdirSync(out, { recursive: true });
const [part, parts] = option('--part', '0/1').split('/').map(Number);       // (several at once, the sounds dealt out)
const done = new Set();
// the acts' groups first (songs 32h to 3Dh): an effect's priority is its group's, and the jump's is 31 in the acts, 1 with the extra life's song
const order = [...Array(at.groups).keys()].sort((a, b) => (b >= 16 && b < 28) - (a >= 16 && a < 28) || a - b);
for (const group of order) {
  const sounds = new Driver().load(group);
  if (!sounds) continue;
  console.log('group', group, sounds.map(s => s.toString(16)).join(' '));
  sounds.forEach((id, place) => {
    if (done.has(id) || (ids && !ids.has(id))) return;
    done.add(id);
    if (done.size % parts !== part) return;
    const d = new Driver();
    d.load(group);
    const lines = [], seen = new Map();
    let loop = -1, last = '';
    d.run(4);
    d.send(place * 2);
    const playing = id >= 0x80 ? 0xDB : 0xDA;
    for (let t = 0; t < most; t++) {
      d.run(1, lines);
      if (t > 8 && !d.ram[playing]) break;
      // the same place in the streams and the same state of the channels: it loops from there (an effect with its tempo's
      // count too; a song's, which goes on through the loop, is less than a tick)
      const first = playing === 0xDA ? 0 : 4;
      const key = Buffer.from(d.ram.subarray(0xDE + first * 30, 0xDE + first * 30 + 120)).toString('latin1')
        + Buffer.from(d.ram.subarray(0x1CF, 0x243)).toString('latin1') + (first ? d.ram.subarray(0xC0, 0xC3).join() : '');
      if (key === last) continue;
      last = key;
      if (seen.has(key) && t > 8) { loop = seen.get(key) + 1; break; }
      seen.set(key, t);
    }
    fs.writeFileSync(path.join(out, `sound_${id.toString(16).padStart(3, '0')}.json`), JSON.stringify({ id, group, loop, priority: id >= 0x80 ? d.ram[0x6D0] : 0, ticks: lines }));
    console.log(' ', id.toString(16), 'ticks', lines.length, loop < 0 ? 'ends' : `loops from ${loop}`, 'group ends at', d.end.toString(16));
  });
}
