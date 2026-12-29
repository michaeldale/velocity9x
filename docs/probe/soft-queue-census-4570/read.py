"""Reads V9XSOFTQ.INI: python read.py <report>...

The share of the time from the first batch to the report, on one core.
"""
import sys

SIZES = ("to 8", "to 16", "to 32", "to 64", "to 128", "to 256", "to 1024",
         "over 1024")
CALLS = ("0", "1", "2", "3-4", "5-8", "9-16", "17-64", "over 64")


def load(path):
    values = {}
    with open(path, encoding="ascii") as report:
        for line in report:
            key, equals, value = line.strip().partition("=")
            if equals:
                values[key] = int(value)
    if values.get("Complete") != 1:
        raise SystemExit(path + ": not a whole report")
    return values


def show(path):
    v = load(path)
    first = (v["TscFirstHigh"] << 32) + v["TscFirstLow"]
    last = (v["TscLastHigh"] << 32) + v["TscLastLow"]
    total = (last - first) / 1000 - v["ReportKCycles"]

    def share(kcycles):
        return 100.0 * kcycles / total

    print("%s: %.0f s, %d flips, writing reports %.1f s" % (
        path, v["Milliseconds"] / 1000, v["Flips"],
        v["ReportKCycles"] * v["Milliseconds"] / ((last - first) / 1000) / 1000))
    print("%-10s %9s %10s %7s %8s %8s" % (
        "pixels", "batches", "triangles", "time %", "convert", "cyc/tri"))
    whole = convert = 0
    rows = [("Size%d" % i, name) for i, name in enumerate(SIZES)]
    rows += [("Alone", "alone"), ("Unreached", "unreached"),
             ("Outside", "outside")]
    for key, name in rows:
        triangles = v[key + "Triangles"]
        kcycles = v[key + "KCycles"]
        if key.startswith("Size"):
            whole += kcycles
            convert += v[key + "ConvertKCycles"]
        print("%-10s %9d %10d %7.1f %8.1f %8.0f" % (
            name, v[key + "Batches"], triangles, share(kcycles),
            share(v[key + "ConvertKCycles"]),
            1000.0 * kcycles / triangles if triangles else 0))
    print("engine %.1f %% of the time, everything else %.1f %%" % (
        share(whole), 100 - share(whole)))
    calls = [v["Calls%d" % i] for i in range(len(CALLS))]
    every = sum(calls) or 1
    print("batches in a call: " + ", ".join(
        "%s: %.0f %%" % (name, 100.0 * count / every)
        for name, count in zip(CALLS, calls)))

    # Four cores, with no cost for sharing: ceilings.
    alone = v["AloneKCycles"]
    shared_convert = convert - v["AloneConvertKCycles"]
    shared_pixels = whole - alone - shared_convert
    other = total - whole
    trial = other + alone + shared_convert + shared_pixels / 4
    queue = other + convert + (whole - convert) / 4
    print("kept on one core: %.1f %% of the time now, %.1f %% once the trial "
          "shares the rest" % (share(alone), 100.0 * alone / trial))
    print("at most, four cores: the trial %.2fx, a queue %.2fx, "
          "a queue over the trial %.2fx" % (
              total / trial, total / queue, trial / queue))
    if 100.0 * alone / trial < 10:
        print("STOP: under the plan's 10 %")


for name in sys.argv[1:]:
    show(name)
