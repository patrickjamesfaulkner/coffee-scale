// Brew codes, read exactly as the scale reads them: a line-for-line port of the
// scale's recipe.cpp, so the page can preview a recipe before it's sent.
//
//   V60, 90C, 45(10):[45]:205(35):{2:20}, swirl pour
//   "Ethiopia Guji", V60, 90C, 45(10):[45]:205(35):{2:20}
//
// tests/brewcode_check.js compares this with the C++ parser on thousands of codes.
(function (root) {
  'use strict';

  const POUR = 'pour', WAIT = 'wait', DRAWDOWN = 'drawdown';
  const MAX_STEPS = 16;
  const DEFAULT_DOSE = 15;
  // The scale's text buffer sizes (each includes the terminator)
  const BREWER_SIZE = 20, NOTE_SIZE = 24, NOTES_SIZE = 48;
  const NAME_MAX = 39;      // bytes of UTF-8

  const f32 = Math.fround;   // the scale works in 32-bit floats
  const isDigit = (c) => c >= '0' && c <= '9';
  const isAlpha = (c) => (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
  const isWordChar = (c) => isAlpha(c) || isDigit(c) || c === '-' || c === "'" || c === '.' || c === '/' || c === '&';
  const isClose = (c) => c === ')' || c === ']' || c === '}';
  const isQuote = (c) => c === '"' || c === '\u201c' || c === '\u201d';

  // Position in UTF-8 bytes, as the scale counts them (1-based in messages)
  function byteLength(s) {
    let n = 0;
    for (let i = 0; i < s.length; i++) {
      const c = s.charCodeAt(i);
      if (c < 0x80) n += 1;
      else if (c < 0x800) n += 2;
      else if (c >= 0xd800 && c <= 0xdbff) { n += 4; i++; }
      else n += 3;
    }
    return n;
  }

  // Like C's strtod at a digit: decimal (45, 45.5, 1e3) or hex (0x2d, 0x.8p1)
  function readNumber(s, p) {
    const hex = /^0[xX](?:([0-9a-fA-F]+)(?:\.([0-9a-fA-F]*))?|\.([0-9a-fA-F]+))(?:[pP]([+-]?\d+))?/.exec(s.slice(p));
    if (hex) {
      let v = hex[1] ? parseInt(hex[1], 16) : 0;
      const frac = hex[2] || hex[3] || '';
      for (let i = 0; i < frac.length; i++) v += parseInt(frac[i], 16) / Math.pow(16, i + 1);
      if (hex[4] !== undefined) v *= Math.pow(2, parseInt(hex[4], 10));
      return { v, p: p + hex[0].length };
    }
    const dec = /^\d+(\.\d*)?([eE][+-]?\d+)?/.exec(s.slice(p));
    return { v: parseFloat(dec[0]), p: p + dec[0].length };
  }

  function parse(code) {
    const s = String(code);
    let p = 0;
    let seenStep = false;
    const r = { name: '', brewer: '', temp: 0, tempUnit: 'C', doseG: 0, steps: [], notes: '' };

    const fail = (msg) => ({ ok: false, error: `${msg} at character ${byteLength(s.slice(0, p)) + 1}`, at: p });
    const skipSpace = () => { while (s[p] === ' ' || s[p] === '\t') p++; };

    // "45" or "2:20" -> seconds; null if it isn't one (p moves as the scale's does)
    const readTime = () => {
      skipSpace();
      if (!isDigit(s[p])) return null;
      let q = p;
      while (isDigit(s[q])) q++;
      let a = Number(s.slice(p, q));
      p = q;
      if (s[p] === ':' && isDigit(s[p + 1])) {
        let e = p + 1;
        while (isDigit(s[e])) e++;
        const b = Number(s.slice(p + 1, e));
        if (b >= 60) return null;
        p = e;
        a = a * 60 + b;
      }
      if (a < 0 || a > 3600) return null;
      return a;
    };

    // Words like "Kalita Wave" or "swirl pour", appended to dst (a buffer of `size`)
    const readWords = (dst, size) => {
      let out = dst;
      if (out.length && out.length + 1 < size) out += ' ';
      for (;;) {
        while (isWordChar(s[p])) {
          if (out.length + 1 < size) out += s[p];
          p++;
        }
        let q = p;
        while (s[q] === ' ' || s[q] === '\t') q++;
        if (q !== p && isAlpha(s[q])) {
          if (out.length + 1 < size) out += ' ';
          p = q;
          continue;
        }
        break;
      }
      return out;
    };

    const addStep = (kind) => {
      if (r.steps.length >= MAX_STEPS) return null;
      const st = { kind, grams: 0, seconds: 0, note: '' };
      r.steps.push(st);
      seenStep = true;
      return st;
    };

    while (p < s.length) {
      const ch = s[p];
      if (ch === ' ' || ch === '\t' || ch === ',' || ch === ':' || ch === ';' || ch === '\n' || ch === '\r') { p++; continue; }

      if (isDigit(ch)) {
        const num = readNumber(s, p);
        const v = num.v;
        p = num.p;
        let q = p;
        while (s[q] === ' ' || s[q] === '\t') q++;
        if (s[q] === '(') {                                   // pour: 45(10) or 45(10 swirl)
          p = q + 1;
          const st = addStep(POUR);
          if (!st) return fail('Too many steps');
          st.grams = f32(v);
          const t = readTime();
          if (t === null) return fail('Expected pour time in seconds');
          st.seconds = t;
          skipSpace();
          if (isAlpha(s[p])) st.note = readWords(st.note, NOTE_SIZE);
          skipSpace();
          if (!isClose(s[p])) return fail("Expected ')'");
          p++;
          continue;
        }
        if (s[p] === '°') p++;                           // degree sign
        const u = (s[p] || '').toUpperCase();
        if ((u === 'C' || u === 'F') && !isAlpha(s[p + 1] || '')) {   // 90C
          r.temp = f32(v);
          r.tempUnit = u;
          p++;
          continue;
        }
        if (u === 'G' && !isAlpha(s[p + 1] || '')) {          // 15g
          r.doseG = f32(v);
          p++;
          continue;
        }
        return fail('Number needs a unit (C, g) or a pour time like 45(10)');
      }

      if (isQuote(ch)) {                                      // the coffee's name: "Ethiopia Guji"
        if (r.name) return fail('Only one name in quotes');
        p++;
        let start = p;
        while (p < s.length && !isQuote(s[p])) p++;
        if (p >= s.length) return fail('Expected closing quote');
        while (start < p && s[start] === ' ') start++;
        let end = p;
        while (end > start && s[end - 1] === ' ') end--;
        if (byteLength(s.slice(start, end)) > NAME_MAX) {
          p = start;
          return fail('Name too long');
        }
        r.name = s.slice(start, end);
        p++;
        continue;
      }

      if (ch === '[' || ch === '{') {                         // wait [45], drawdown {2:20}
        p++;
        const st = addStep(ch === '[' ? WAIT : DRAWDOWN);
        if (!st) return fail('Too many steps');
        const t = readTime();
        if (t === null) return fail(ch === '[' ? 'Expected wait time' : 'Expected drawdown time');
        st.seconds = t;
        skipSpace();
        if (!isClose(s[p])) return fail('Expected closing bracket');
        p++;
        continue;
      }

      if (isAlpha(ch)) {                                      // brewer name, or notes after the steps
        if (!seenStep && !r.brewer) r.brewer = readWords(r.brewer, BREWER_SIZE);
        else r.notes = readWords(r.notes, NOTES_SIZE);
        continue;
      }
      return fail('Unexpected character');
    }

    let anyPour = false;
    for (let i = 0; i < r.steps.length; i++) {
      if (r.steps[i].kind === POUR) anyPour = true;
      if (r.steps[i].kind === DRAWDOWN && i !== r.steps.length - 1) return { ok: false, error: 'Drawdown {..} must be the last step' };
    }
    if (!anyPour) return { ok: false, error: 'No pours found, e.g. 45(10)' };
    r.ok = true;
    return r;
  }

  const dose = (r) => (r.doseG > 0 ? r.doseG : DEFAULT_DOSE);
  const water = (r) => r.steps.reduce((w, st) => (st.kind === POUR ? f32(w + st.grams) : w), 0);
  const ratio = (r) => f32(water(r) / dose(r));

  // The timeline: each step's start and end (s) and the total water before and after it.
  // doseG = the coffee actually used: pours scale by doseG / dose, times stay as written.
  function plan(r, doseG) {
    const scale = doseG > 0 ? f32(doseG / dose(r)) : 1;
    let t = 0, w = 0;
    return r.steps.map((st) => {
      const ps = { kind: st.kind, start: t, fromG: w, note: st.note || (st.kind === POUR && r.notes ? r.notes : '') };
      if (st.kind === POUR) { w = f32(w + st.grams * scale); t += st.seconds; }   // one rounding, like the scale's fused multiply-add
      else if (st.kind === WAIT) t += st.seconds;
      else if (st.seconds > t) t = st.seconds;
      ps.end = t;
      ps.toG = w;
      return ps;
    });
  }

  const mmss = (s) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;
  const grams = (g) => `${Number.isInteger(g) ? g : +g.toFixed(1)} g`;
  // "Ethiopia Guji • V60 • 90°C", or "V60 • 90°C" with no name, as on the scale
  function title(r) {
    const parts = [r.name || r.brewer || 'Recipe'];
    if (r.name && r.brewer) parts.push(r.brewer);
    if (r.temp > 0) parts.push(`${r.temp.toFixed(0)}\u00b0${r.tempUnit}`);
    return parts.join(' \u2022 ');
  }
  // "250 g • 2:20 • 1:16.7 ratio"
  function summary(r) {
    const steps = plan(r);
    const total = steps.length ? steps[steps.length - 1].end : 0;
    return `${water(r).toFixed(0)} g • ${mmss(total)} • 1:${ratio(r).toFixed(1)} ratio`;
  }

  // A brew code from parts (the step-by-step form)
  // Steps with nothing filled in are left out.
  function build({ name = '', brewer = '', temp = '', tempUnit = 'C', dose: d = '', steps = [], drawdown = '', notes = '' }) {
    const parts = [];
    const coffee = name.replace(/["\u201c\u201d]/g, '').trim();
    if (coffee) parts.push(`"${coffee}"`);
    if (brewer.trim()) parts.push(brewer.trim());
    if (String(temp).trim()) parts.push(`${String(temp).trim()}${tempUnit}`);
    if (String(d).trim()) parts.push(`${String(d).trim()}g`);
    const time = (sec) => (sec >= 60 ? mmss(sec) : String(sec));
    const filled = steps.filter((st) => String(st.grams || '').trim() || String(st.seconds || '').trim());
    const seq = filled.map((st) =>
      st.kind === WAIT ? `[${time(+st.seconds || 0)}]` : `${+st.grams || 0}(${time(+st.seconds || 0)}${st.note && st.note.trim() ? ' ' + st.note.trim() : ''})`);
    if (String(drawdown).trim()) seq.push(`{${String(drawdown).trim()}}`);
    let code = parts.join(', ');
    if (seq.length) code += (code ? ', ' : '') + seq.join(':');
    if (notes.trim()) code += `, ${notes.trim()}`;
    return code;
  }

  root.BrewCode = { parse, plan, dose, water, ratio, title, summary, build, mmss, grams, POUR, WAIT, DRAWDOWN, DEFAULT_DOSE };
})(typeof window !== 'undefined' ? window : this);
