#!/usr/bin/env python3
# referencies.py - Les referències de la Pro-Q 3 per a les proves de l'EQ (tests/proq3_refs.h).
#
# Llegeix les sortides de mesura.py (l'impuls passat per la Pro-Q 3 amb --render-batch) i en treu la resposta (dB) a
# 32 freqüències, de 20 Hz a 20 kHz, per a unes quantes configuracions de cada forma i pendent.
#   python3 referencies.py carpeta_de_mesures > ../../tests/proq3_refs.h
import json, sys, os, numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import wavio
base = sys.argv[1]
SHAPE = {"Bell": "BELL", "Low Shelf": "LSHV", "Low Cut": "LCUT", "High Shelf": "HSHV", "High Cut": "HCUT", "Notch": "NOTCH",
         "Band Pass": "BP", "Tilt Shelf": "TILT", "Flat Tilt": "FTILT"}
def slope(s):
    if s is None: return 12
    return 0 if s == "Brickwall" else int(s.split()[0])
F = 20.0 * 1000.0 ** (np.arange(32) / 31.0)
rows = []
seen = {}
for d in sorted(os.listdir(base)):
    jf = os.path.join(base, d, "jobs.json")
    if not os.path.exists(jf): continue
    for n, k in json.load(open(jf)):
        if k["shape"] == "Bell" and k.get("slope") not in (None, "12 dB/oct"): continue      # (la campana no té pendent)
        if k["shape"] in ("Low Shelf", "High Shelf", "Tilt Shelf") and k.get("slope") == "Brickwall": continue
        if k["shape"] == "Flat Tilt" and abs(k.get("g", 0)) > 24: continue
        fs, y = wavio.read(os.path.join(base, d, n + ".wav"))
        key = (k["shape"], k.get("slope"), fs)
        seen[key] = seen.get(key, 0) + 1
        if seen[key] > 4: continue
        h = y[1000:] / 0.5
        H = np.fft.rfft(h); fr = np.fft.rfftfreq(len(h), 1 / fs)
        mag = np.interp(F, fr, np.abs(H))
        db = 20 * np.log10(np.maximum(mag, 1e-10))
        rows.append((SHAPE[k["shape"]], k["f"], k.get("g", 0), k.get("q", 1), slope(k.get("slope")), fs, db))
print("// proq3_refs.h - generat per tools/proq3/referencies.py: la resposta de la FabFilter Pro-Q 3 (Zero Latency)")
print("// a 32 freqüències (20 Hz - 20 kHz, logarítmiques), per a unes quantes bandes. No l'editis a mà.")
print("#pragma once")
print("struct ProQ3Ref { const char* shape; double f, g, q; int slope; double fs; double db[32]; };")
print("static const ProQ3Ref kProQ3Refs[] = {")
for sh, f, g, q, sl, fs, db in rows:
    print('    { "%s", %g, %g, %g, %d, %d, { %s } },' % (sh, f, g, q, sl, fs, ", ".join("%.3f" % v for v in db)))
print("};")
