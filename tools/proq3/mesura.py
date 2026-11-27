#!/usr/bin/env python3
# mesura.py - Les mesures de la FabFilter Pro-Q 3 per a l'EQ del mesclador (core/mixer/ProEq.h).
#
#   python3 mesura.py carpeta        # escriu els impulsos, les feines i l'ordre per fer-les
#
# A la carpeta: imp48.wav i imp96.wav (un impuls de 0,5 a la mostra 1000) i una subcarpeta per conjunt, amb jobs.json
# (la configuració de cada sortida) i j.txt (les feines de --render-batch). Després cal fer passar l'impuls per la
# Pro-Q 3 (la del Mac; Zero Latency, l'ajust de fàbrica) amb l'app:
#   "Console Lab Mixer" --render-batch "Pro-Q 3" imp96.wav general96/j.txt     (i la resta: les diu l'script)
# i fer les referències de les proves:
#   python3 referencies.py carpeta > ../../tests/proq3_refs.h
import json, os, sys, numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import wavio

out = sys.argv[1] if len(sys.argv) > 1 else "proq3_mesures"
os.makedirs(out, exist_ok=True)
for fs in (48000, 96000):
    x = np.zeros(65536 * (fs // 48000)); x[1000] = 0.5
    wavio.write(os.path.join(out, "imp%d.wav" % (fs // 1000)), x, fs)

SL = ["6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "30 dB/oct", "36 dB/oct", "48 dB/oct", "72 dB/oct", "96 dB/oct", "Brickwall"]
KEY = {"shape": "Band 1 Shape", "f": "Band 1 Frequency", "g": "Band 1 Gain", "q": "Band 1 Q", "slope": "Band 1 Slope"}
sets = {}
def add(name, **k): sets.setdefault(name, []).append(k)

# general: totes les formes, a 100 Hz, 1 kHz i 10 kHz
for g in (-18, -6, 6, 18):
    for q in (0.2, 0.5, 1, 3, 10):
        for f in (100, 1000, 10000, 18000): add("general", shape="Bell", f=f, g=g, q=q)
for sh in ("Low Shelf", "High Shelf", "Tilt Shelf", "Flat Tilt"):
    for g in (-12, 12):
        for q in (0.2, 0.71, 1, 3):
            for f in (100, 1000, 10000):
                for sl in SL[1:4:2] + ["6 dB/oct"]: add("general", shape=sh, f=f, g=g, q=q, slope=sl)
for sh in ("Low Cut", "High Cut"):
    for sl in SL:
        for q in (0.2, 0.71, 1, 3):
            for f in (100, 1000, 10000): add("general", shape=sh, f=f, q=q, slope=sl)
for sh in ("Notch", "Band Pass"):
    for sl in ("6 dB/oct", "12 dB/oct", "24 dB/oct", "48 dB/oct"):
        for q in (0.2, 1, 3, 10):
            for f in (100, 1000, 10000): add("general", shape=sh, f=f, q=q, slope=sl)
# campanes fins a Nyquist (48 kHz): la regla dels punts i la referència de Nyquist
for f in (200, 500, 1000, 2000, 3000, 5000, 7000, 8000, 10000, 12000, 14000, 16000, 18000, 20000, 22000):
    for g, q in ((18, 1), (12, 3), (-12, 0.5), (6, 0.3)): add("campanes", shape="Bell", f=f, g=g, q=q)
# la Q de les campanes (els punts) i de les prestatgeries
for q in (0.1, 0.5, 0.8, 1, 1.2, 1.5, 2, 2.5, 3, 4, 6, 10, 20, 30, 40):
    for g in (3, 12, 24): add("campanesQ", shape="Bell", f=5000, g=g, q=q)
for q in (0.1, 0.2, 0.3, 0.5, 0.71, 1, 1.5, 2, 3, 5, 10, 20):
    for g in (-24, -6, 3, 12, 24): add("prestatgeriesQ", shape="Low Shelf", f=1000, g=g, q=q, slope="12 dB/oct")
# tots els pendents de prestatgeries, Notch i Band Pass; el Brickwall; el Flat Tilt
for sh in ("Low Shelf", "High Shelf"):
    for sl in SL[:-1]:
        for q in (0.3, 1, 3, 10):
            for g in (-12, 18): add("pendents", shape=sh, f=1000, g=g, q=q, slope=sl)
for sh in ("Notch", "Band Pass"):
    for sl in SL[:-1]:
        for q in (0.3, 1, 3, 10): add("pendents", shape=sh, f=1000, q=q, slope=sl)
for sh in ("Low Cut", "High Cut"):
    for q in (0.3, 1, 3):
        for f in (100, 1000, 5000): add("pendents", shape=sh, f=f, q=q, slope="Brickwall")
for g in (-30, -24, -12, -6, -3, 3, 6, 12, 24, 30): add("pendents", shape="Flat Tilt", f=1000, g=g, q=1, slope="12 dB/oct")

rates = {"general": (48, 96), "campanes": (48,), "campanesQ": (48,), "prestatgeriesQ": (96,), "pendents": (96,)}
for name, jobs in sets.items():
    for r in rates[name]:
        d = os.path.join(out, "%s%d" % (name, r))
        os.makedirs(d, exist_ok=True)
        named = [("m%d" % i, k) for i, k in enumerate(jobs)]
        json.dump(named, open(os.path.join(d, "jobs.json"), "w"))
        with open(os.path.join(d, "j.txt"), "w") as fh:
            for n, k in named:
                fh.write(n + ".wav\tBand 1 Used=Used\t" + "\t".join("%s=%s" % (KEY[a], b) for a, b in k.items()) + "\n")
        print('"Console Lab Mixer" --render-batch "Pro-Q 3" %s/imp%d.wav %s/j.txt' % (out, r, d))
