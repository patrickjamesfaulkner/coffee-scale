// Talking to the scale: over Bluetooth (Web Bluetooth, Nordic UART service), or to a
// pretend scale for trying the page without one. Both take the scale's text commands
// (list, show, add, set, del, reset) and resolve with the reply's lines; over
// Bluetooth the scale ends each reply with a blank line.
(function (root) {
  'use strict';

  const NUS = '6e400001-b5a3-f393-e0a9-e50e24dcca9e';
  const RX = '6e400002-b5a3-f393-e0a9-e50e24dcca9e';   // we write commands here
  const TX = '6e400003-b5a3-f393-e0a9-e50e24dcca9e';   // replies arrive here
  const PIECE = 20;                 // bytes per write: fits any Bluetooth packet size
  const REPLY_TIMEOUT_MS = 8000;
  const MAX_RECIPES = 12;
  const CODE_MAX = 159;             // bytes in one brew code
  const EXAMPLES = [
    'V60, 90C, 45(10):[45]:205(35):{2:20}',
    'Orea, 90C, 45(10):[45]:205(35):{2:00}, swirl pour',
  ];
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

  class BluetoothScale {
    constructor() {
      this.device = null;
      this.rx = null;
      this.onstate = () => {};
      this.text = '';
      this.waiting = null;          // the command waiting for its reply
      this.skipping = false;        // dropping the rest of a reply that came too late
      this.queue = Promise.resolve();
      this.decoder = new TextDecoder();
    }

    static supported() { return typeof navigator !== 'undefined' && !!navigator.bluetooth; }
    get name() { return (this.device && this.device.name) || 'Coffee Scale'; }
    get connected() { return !!(this.rx && this.device && this.device.gatt.connected); }

    // choose = show Chrome's device picker (the first time); otherwise reconnect to the same scale
    async connect(choose = true) {
      if (choose || !this.device) {
        this.device = await navigator.bluetooth.requestDevice({
          filters: [{ services: [NUS] }, { namePrefix: 'Coffee Scale' }],
          optionalServices: [NUS],
        });
        this.device.addEventListener('gattserverdisconnected', () => this.dropped());
      }
      this.onstate('connecting');
      try {
        const server = await this.device.gatt.connect();
        const service = await server.getPrimaryService(NUS);
        this.rx = await service.getCharacteristic(RX);
        const tx = await service.getCharacteristic(TX);
        tx.addEventListener('characteristicvaluechanged', (e) => this.received(e.target.value));
        await tx.startNotifications();
      } catch (e) {
        this.rx = null;
        this.onstate('disconnected');
        throw e;
      }
      this.text = '';
      this.skipping = false;
      this.onstate('connected');
    }

    disconnect() {
      if (this.device && this.device.gatt.connected) this.device.gatt.disconnect();
    }

    dropped() {
      this.rx = null;
      if (this.waiting) {
        clearTimeout(this.waiting.timer);
        this.waiting.reject(new Error('The scale disconnected'));
        this.waiting = null;
      }
      this.onstate('disconnected');
    }

    received(view) {
      this.text += this.decoder.decode(view, { stream: true });
      let i;
      while ((i = this.text.indexOf('\n')) >= 0) {
        const line = this.text.slice(0, i).replace(/\r$/, '');
        this.text = this.text.slice(i + 1);
        if (this.skipping) {
          if (line === '') this.skipping = false;
        } else if (this.waiting) {
          if (line !== '') this.waiting.lines.push(line);
          else {
            const w = this.waiting;
            this.waiting = null;
            clearTimeout(w.timer);
            w.resolve(w.lines);
          }
        }
      }
    }

    // One command at a time; resolves with the reply's lines
    command(text) {
      const run = () => new Promise((resolve, reject) => {
        if (!this.connected) { reject(new Error('Not connected')); return; }
        const timer = setTimeout(() => {
          this.waiting = null;
          this.skipping = true;
          reject(new Error("The scale didn't answer"));
        }, REPLY_TIMEOUT_MS);
        this.waiting = { lines: [], resolve, reject, timer };
        const bytes = new TextEncoder().encode(text + '\n');
        (async () => {
          for (let i = 0; i < bytes.length; i += PIECE) {
            const piece = bytes.slice(i, i + PIECE);
            if (this.rx.writeValueWithResponse) await this.rx.writeValueWithResponse(piece);
            else await this.rx.writeValue(piece);
          }
        })().catch((e) => {
          clearTimeout(timer);
          this.waiting = null;
          reject(e);
        });
      });
      const result = this.queue.then(run, run);
      this.queue = result.catch(() => {});
      return result;
    }
  }

  // A pretend scale that answers exactly as the real one does (console.cpp)
  class DemoScale {
    constructor() {
      this.codes = EXAMPLES.slice();
      this.connected = false;
      this.onstate = () => {};
    }
    get name() { return 'Demo scale'; }
    async connect() {
      this.onstate('connecting');
      await sleep(500);
      this.connected = true;
      this.onstate('connected');
    }
    disconnect() {
      this.connected = false;
      this.onstate('disconnected');
    }
    async command(text) {
      await sleep(150);
      if (!this.connected) throw new Error('Not connected');
      return this.reply(text);
    }

    reply(line) {
      const out = [];
      const say = (s) => out.push(s);
      const B = root.BrewCode;
      const number = (arg) => (/^\s*-?\d+\s*$/.test(arg) ? parseInt(arg, 10) - 1 : -1);
      const bytes = (s) => new TextEncoder().encode(s).length;
      const list = () => {
        if (!this.codes.length) say('No recipes saved. Add one with: add <brew code>');
        this.codes.forEach((c, i) => say(`${String(i + 1).padStart(2)}  ${c}`));
      };
      const show = (i) => {
        const r = i >= 0 && i < this.codes.length ? B.parse(this.codes[i]) : null;
        if (!r) { say(`No recipe ${i + 1} (there are ${this.codes.length})`); return; }
        say(`${B.title(r)}: ${B.dose(r).toFixed(0)} g coffee, ${B.water(r).toFixed(0)} g water (1:${B.ratio(r).toFixed(1)})`);
        for (const p of B.plan(r)) {
          const span = `${B.mmss(p.start)}-${B.mmss(p.end)}`;
          if (p.kind === B.POUR) say(`  ${span}  pour ${(p.toG - p.fromG).toFixed(0)} g, to ${p.toG.toFixed(0)} g  ${p.note}`);
          else say(`  ${span}  ${p.kind}`);
        }
      };
      const check = (code) => {
        if (bytes(code) > CODE_MAX) return `Too long: brew codes can be up to ${CODE_MAX} characters`;
        const r = B.parse(code);
        return r.ok ? '' : r.error;
      };

      const m = /^\s*([A-Za-z]*)\s*(.*)$/.exec(line);
      const cmd = m[1].toLowerCase();
      const arg = m[2].replace(/^\s+/, '');
      if (!line.trim()) return out;
      if (cmd === 'list') list();
      else if (cmd === 'show') show(number(arg));
      else if (cmd === 'add') {
        let err;
        if (!arg) say('Add what? e.g. add V60, 90C, 45(10):[45]:205(35):{2:20}');
        else if (this.codes.length >= MAX_RECIPES) say(`Not added: Full: delete one first (up to ${MAX_RECIPES} recipes)`);
        else if ((err = check(arg))) say(`Not added: ${err}`);
        else {
          this.codes.push(arg);
          say(`Added as recipe ${this.codes.length}`);
          show(this.codes.length - 1);
        }
      } else if (cmd === 'set') {
        const sm = /^(-?\d+)\s*(.*)$/.exec(arg);
        let err;
        if (!sm) say('Set which? e.g. set 2 V60, 90C, 45(10):[45]:205(35):{2:20}');
        else if (!sm[2]) say(`Set recipe ${sm[1]} to what? e.g. set ${sm[1]} V60, 90C, 45(10):[45]:205(35):{2:20}`);
        else {
          const i = parseInt(sm[1], 10) - 1;
          if (i < 0 || i >= this.codes.length) say(`Not saved: No recipe ${i + 1} (there are ${this.codes.length})`);
          else if ((err = check(sm[2]))) say(`Not saved: ${err}`);
          else {
            this.codes[i] = sm[2];
            say(`Saved recipe ${i + 1}`);
            show(i);
          }
        }
      } else if (cmd === 'del') {
        const i = number(arg);
        if (i < 0 || i >= this.codes.length) say(`No recipe ${i + 1} (there are ${this.codes.length})`);
        else {
          this.codes.splice(i, 1);
          say(`Deleted. ${this.codes.length} left`);
        }
      } else if (cmd === 'reset') {
        this.codes = EXAMPLES.slice();
        say('Back to the example recipes');
        list();
      } else if (cmd === 'info') {
        // The pretend scale has whatever colour the page already has, so the demo never changes it
        const accent = (typeof document !== 'undefined' &&
          getComputedStyle(document.documentElement).getPropertyValue('--accent').trim()) || '#26dbff';
        say('name Demo scale');
        say('firmware demo');
        say(`accent ${accent.toUpperCase()}`);
        say(`recipes ${this.codes.length} of ${MAX_RECIPES}`);
      } else if (cmd === 'help') say('Commands: list, show <n>, add <code>, set <n> <code>, del <n>, reset, info');
      else say(`Unknown command '${line}'. Type help for the list`);
      return out;
    }
  }

  // "list" reply -> [{ n, code }]
  function parseList(lines) {
    const out = [];
    for (const l of lines) {
      const m = /^\s*(\d+)  (.*)$/.exec(l);
      if (m) out.push({ n: parseInt(m[1], 10), code: m[2] });
    }
    return out;
  }

  root.Scale = { BluetoothScale, DemoScale, parseList, MAX_RECIPES, CODE_MAX };
})(typeof window !== 'undefined' ? window : this);
