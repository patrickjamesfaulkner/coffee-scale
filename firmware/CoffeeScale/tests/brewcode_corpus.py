# Brew codes for the parser cross-check (brewcode_check.cpp vs ../web/brewcode.js):
# well-formed recipes, near misses and random mutations, from a fixed seed.
import random
import sys

rnd = random.Random(int(sys.argv[1]) if len(sys.argv) > 1 else 1)
BREWERS = ["V60", "Orea", "Kalita Wave", "April", "Origami Air", "Switch", "Chemex 6-cup", "UFO", "Mugen", "Kono's"]
TEMPS = ["90C", "92C", "93°C", "194F", "88c", "95 C", "90.5C"]
DOSES = ["15g", "20g", "16.5g", "12G", "30g"]
NOTES = ["swirl", "swirl pour", "static", "stir gently", "spin", "pulse & swirl", "rao spin"]
NAMES = ["Ethiopia Guji", "Finca 1931 Gesha", "Caf\u00e9 Pe\u00f1as", "  padded  ", "", "Kenya AA (washed)", "Se\u00f1or \u00d1and\u00fa",
         "0123456789012345678901234567890123456789", "012345678901234567890123456789012345678", "\u65e5\u672c\u306e\u8c46", "\U0001f642 smile"]
QUOTES = [('"', '"'), ('\u201c', '\u201d'), ('\u201d', '\u201c'), ('"', '\u201d'), ('"', '')]
JUNK = list("()[]{}:;,. -'&/\t0123456789abcCgGfFxX\u00b0\u00e9#+=\"\u201c\u201d") + ["  ", "1:", ":60", "(", "[", "{"]

def time():
    s = rnd.choice([5, 10, 15, 20, 30, 35, 40, 45, 60, 65, 90, 125, 3599, 3601])
    return str(s) if s < 60 or rnd.random() < 0.3 else f"{s // 60}:{s % 60:02d}"

def pour():
    g = rnd.choice(["45", "50", "60", "205", "100", "33.3", "0", "1e2", "0x2d", "250"])
    note = (" " + rnd.choice(NOTES)) if rnd.random() < 0.25 else ""
    return f"{g}({time()}{note})"

def recipe():
    parts = []
    if rnd.random() < 0.4:
        o, q = rnd.choice(QUOTES)
        parts.append(o + rnd.choice(NAMES) + q)
    if rnd.random() < 0.85: parts.append(rnd.choice(BREWERS))
    if rnd.random() < 0.7: parts.append(rnd.choice(TEMPS))
    if rnd.random() < 0.3: parts.append(rnd.choice(DOSES))
    steps = []
    for i in range(rnd.randint(0, 7)):
        steps.append(pour() if rnd.random() < 0.6 else f"[{time()}]")
    if rnd.random() < 0.6: steps.append("{" + time() + rnd.choice(["}", "}", "]"]))
    sep = rnd.choice([":", ":", ": ", " "])
    code = rnd.choice([", ", " ", ","]).join(parts + ([sep.join(steps)] if steps else []))
    if rnd.random() < 0.35: code += rnd.choice([", ", " "]) + rnd.choice(NOTES)
    return code

def mutate(code):
    code = list(code)
    for _ in range(rnd.randint(1, 3)):
        op = rnd.random()
        i = rnd.randint(0, len(code))
        if op < 0.4: code.insert(i, rnd.choice(JUNK))
        elif op < 0.7 and code: del code[min(i, len(code) - 1)]
        elif code: code[min(i, len(code) - 1)] = rnd.choice(JUNK)
    return "".join(code)

out = ["V60, 90C, 45(10):[45]:205(35):{2:20}", "Orea, 90C 45(10):[45]:205(35):{2:00], swirl pour",
       "Kalita Wave 92°C 15g 30(10):[30]:70(15):[10]:80(15):70(15 static):{3:00}", "Switch, 194F, 50(10):200(40)",
       "V60, 90C, 45(10):[45:205(35)", "V60, 90C, 45:[45]", "V60, 90C, [45]:{2:20}", "V60, 90C, 45(10):{2:20}:100(20)",
       "", "   ", "45(10)", "10(5)" * 17, "Café, 45(10)", "V60 0x2d(10)", "V60 45(1:99)", "V60 45(3601)"]
while len(out) < 6000:
    c = recipe()
    out.append(mutate(c) if rnd.random() < 0.45 else c)
for c in out:
    print(c.replace("\n", " ").replace("\r", " "))
