"""Medians of the timed runs per setting, and frame checksums against `off`.

Run in this folder: python compare.py off w1 w2 off2
"""
import configparser
import glob
import re
import statistics
import sys

tags = sys.argv[1:]


def ini(path):
    parser = configparser.ConfigParser(strict=False, interpolation=None)
    parser.optionxform = str
    parser.read(path, encoding="latin-1")
    return parser


times = {}
for tag in tags:
    for path in sorted(glob.glob(tag + "-[0-9]-*.INI")):
        for name, section in ini(path).items():
            if not name.startswith("Test."):
                continue
            cycles = [int(v) for k, v in section.items() if re.match(r"Batch\.\d+$", k)]
            iterations = section.get("IterationsPerBatch")
            if cycles and iterations:
                value = statistics.median(cycles) / int(iterations) / 1e6
                times.setdefault(name[5:], {}).setdefault(tag, []).append(value)
print("Mcycles per iteration, median (lowest to highest); share of off")
for name in sorted(times):
    row = "%-20s" % name
    base = statistics.median(times[name].get(tags[0], [0]))
    for tag in tags:
        v = times[name].get(tag)
        if v:
            m = statistics.median(v)
            row += "  %s %.3f (%.3f-%.3f) %3.0f%%" % (
                tag, m, min(v), max(v), 100 * m / base if base else 0)
    print(row)

names = {}
for line in open(tags[0] + "-FRAMES.TXT", encoding="latin-1"):
    if "=" in line:
        key, value = line.strip().split("=", 1)
        names[key] = value


def sums(tag):
    found = {}
    for line in open(tag + "-SUMS.TXT", encoding="latin-1"):
        part = line.split()
        if len(part) == 3 and part[0].upper().endswith(".BMP"):
            found[part[0]] = part[1]
    return found


first = sums(tags[0])
for tag in tags[1:]:
    other = sums(tag)
    changed = [k for k in first if other.get(k) != first[k]]
    kinds = sorted({re.sub(r"[.\d].*", "", names.get(k, k)[5:]) for k in changed})
    print("frames %s against %s: %d compared, %d differ %s" % (
        tag, tags[0], len(first), len(changed), " ".join(kinds)))
