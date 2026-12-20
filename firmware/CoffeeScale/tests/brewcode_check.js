// The web page's parser (../web/brewcode.js) on the same codes as brewcode_check.cpp,
// printed the same way. Run with JavaScriptCore's shell: see `make web`.
load(arguments[0]);
const lines = readFile(arguments[1]).split('\n');
if (lines[lines.length - 1] === '') lines.pop();
// %.3f as C prints it: exact ties round to even (toFixed rounds them up), and no
// exponents (toFixed switches to them from 1e21)
function f3(x) {
  if (!isFinite(x)) return x > 0 ? 'inf' : x < 0 ? '-inf' : 'nan';
  if (Math.abs(x) >= 1e21) return `${BigInt(x)}.000`;
  const exact = Math.abs(x).toFixed(40);               // every digit of the double
  const [whole, frac] = exact.split('.');
  let digits = BigInt(whole + frac.slice(0, 3));
  const rest = frac.slice(3);
  const half = '5' + '0'.repeat(rest.length - 1);
  if (rest > half || (rest === half && digits % 2n === 1n)) digits += 1n;
  const s = digits.toString().padStart(4, '0');
  const out = `${s.slice(0, -3)}.${s.slice(-3)}`;
  return x < 0 && digits !== 0n ? `-${out}` : out;
}
const out = [];
for (const code of lines) {
  const r = BrewCode.parse(code);
  if (!r.ok) { out.push(`ERR|${r.error}`); continue; }
  let s = `OK|${r.name}|${r.brewer}|${f3(r.temp)}${r.tempUnit}|${f3(r.doseG)}|${r.notes}`;
  for (const st of r.steps) s += `|${st.kind} ${f3(st.grams)} ${st.seconds} ${st.note}`;
  s += `|water ${f3(BrewCode.water(r))} ratio ${f3(BrewCode.ratio(r))}`;
  for (const dose of [0, Math.fround(16.5)])
    for (const p of BrewCode.plan(r, dose)) s += `|${p.start}-${p.end} ${f3(p.fromG)}-${f3(p.toG)} ${p.note}`;
  out.push(s);
}
print(out.join('\n'));
