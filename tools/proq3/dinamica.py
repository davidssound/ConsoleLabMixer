#!/usr/bin/env python3
# dinamica.py - Les mesures de les bandes dinàmiques de la FabFilter Pro-Q 3 (pq::Dynamics, core/mixer/ProEq.h).
#
#   python3 dinamica.py mesura carpeta     # escriu els senyals i les feines, i diu les ordres per fer-les passar
#   python3 dinamica.py refs carpeta > ../../tests/proq3_dyn_refs.h      # les referències de les proves
#
# Els senyals (48 kHz, un to sinusoïdal que canvia de nivell):
#   S  escala: de -80 a 0 dBFS de 2 en 2 dB, 0,5 s cada graó          -> la corba estàtica (el guany a cada graó)
#   T  dos tons: l'escala a una altra freqüència i una sonda a -80 dB   -> la resposta del detector
#   B  ràfegues: -60, -20, -50, -20 (50 ms), -50, -30, -50 dBFS         -> l'atac i l'alliberament
#   A  Auto: L1 durant D segons i després -50 dBFS                      -> el llindar Auto
# A totes, Threshold -50 (S, T) o -40 (B) dBFS; el guany es mesura amb un lock-in a la freqüència del to (o de la sonda).
# Les feines es fan amb l'app:  "Console Lab Mixer" --render-batch "Pro-Q 3" senyal.wav feines.txt
import json, os, sys, numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import wavio

FS = 48000
SHAPE = {"BELL": "Bell", "LSHV": "Low Shelf", "HSHV": "High Shelf", "TILT": "Tilt Shelf"}
BURST = [(-60, 1), (-20, 1), (-50, 2), (-20, 0.05), (-50, 1), (-30, 1), (-50, 1.5)]

# Els casos: (nom, senyal, to, sonda, forma, f, q, rang, llindar ("auto" o dBFS), paràmetres del senyal)
CASES = []
for q in (0.3, 1, 4):
    for r in (-12, 12, -24):
        CASES.append(("S_bell_q%g_r%d" % (q, r), "S", 1000, 0, "BELL", 1000, q, r, -50, None))
CASES += [("S_ls_r-12", "S", 100, 0, "LSHV", 1000, 1, -12, -50, None), ("S_hs_r-12", "S", 10000, 0, "HSHV", 1000, 1, -12, -50, None),
          ("S_tilt_r-12", "S", 100, 0, "TILT", 1000, 1, -12, -50, None), ("S_auto_r-12", "S", 1000, 0, "BELL", 1000, 1, -12, "auto", None)]
for ft in (250, 707, 2000, 8000):
    CASES.append(("T_bell_t%d" % ft, "T", ft, 1000, "BELL", 1000, 1, -12, -50, None))
CASES += [("T_ls_t2000", "T", 2000, 100, "LSHV", 1000, 1, -12, -50, None), ("T_hs_t500", "T", 500, 10000, "HSHV", 1000, 1, -12, -50, None)]
for f, q in ((1000, 1), (1000, 0.3), (10000, 1), (300, 1)):
    CASES.append(("B_bell_f%d_q%g" % (f, q), "B", f, 0, "BELL", f, q, -12, -40, None))
for L1, D in ((-10, 0.05), (-10, 10), (-25, 10)):
    CASES.append(("A_%d_%g" % (L1, D), "A", 1000, 0, "BELL", 1000, 1, -30, "auto", (L1, D)))

def levels(kind, extra):
    if kind in ("S", "T"): return np.repeat(np.arange(-80, 1, 2.0), FS // 2)
    segs = BURST if kind == "B" else [(extra[0], extra[1]), (-50, 4)]
    return np.concatenate([np.full(int(s * FS), l, float) for l, s in segs])
def signal(case):
    name, kind, ft, probe, *_rest, extra = case
    lv = levels(kind, extra); t = np.arange(len(lv)) / FS
    x = 10 ** (lv / 20) * np.sin(2 * np.pi * ft * t)
    if kind == "T": x = x + 10 ** (-80 / 20) * np.sin(2 * np.pi * probe * t)
    return x
def points(case):
    # els punts on es mesura: (inici, mostres de la finestra, freqüència)
    name, kind, ft, probe, *_rest, extra = case
    if kind in ("S", "T"): return [(i * FS // 2 + FS // 4, FS // 5, probe or ft) for i in range(41)]
    lv = levels(kind, extra)
    if kind == "A": return [(int(t * FS) - 1200, 2400, ft) for t in np.arange(extra[1] + 0.8, extra[1] + 3.9, 0.1)]
    per = max(12, int(round(FS / ft * max(1, round(ft / 500)))))
    edges = np.where(np.diff(lv) != 0)[0] / FS
    out = []
    for t in np.arange(0.9, len(lv) / FS - 0.05, 0.01):
        if np.any(abs(edges - t) < 0.004): continue
        out.append((int(t * FS) - per // 2, per, ft))
    return out
def gain(x, y, a, n, f):
    t = np.arange(a, a + n) / FS
    w = np.blackman(n) if n >= 2400 else np.ones(n)
    e = np.exp(-2j * np.pi * f * t) * w
    return 20 * np.log10(abs(np.sum(y[a:a + n] * e)) / abs(np.sum(x[a:a + n] * e)))

if __name__ == "__main__":
    mode, out = sys.argv[1], sys.argv[2]
    if mode == "mesura":
        os.makedirs(out, exist_ok=True)
        for c in CASES:
            name, kind, ft, probe, shape, f, q, r, thr, extra = c
            wavio.write(os.path.join(out, name + "_in.wav"), signal(c), FS)
            sets = ["Band 1 Used=Used", "Band 1 Shape=" + SHAPE[shape], "Band 1 Frequency=%g" % f, "Band 1 Q=%g" % q, "Band 1 Dynamic Range=%g" % r]
            if thr != "auto": sets.append("Band 1 Threshold=%g" % thr)
            with open(os.path.join(out, name + ".txt"), "w") as fh: fh.write(name + "_out.wav\t" + "\t".join(sets) + "\n")
            print('"Console Lab Mixer" --render-batch "Pro-Q 3" %s/%s_in.wav %s/%s.txt' % (out, name, out, name))
    else:
        print("// proq3_dyn_refs.h - Generat per tools/proq3/dinamica.py (no el toquis a mà): la Pro-Q 3 amb bandes dinàmiques.")
        print("// Cada cas: el senyal (S, T, B, A: vegeu dinamica.py), la banda i el guany mesurat (dB) a cada punt.")
        print("#pragma once")
        print("namespace proq3dyn {")
        print("struct Case { const char* name; char kind; double tone, probe; const char* shape; double f, q, range, thr; bool autoThr;")
        print("              double l1, dur; int n; const int* at; const int* len; const float* db; };")
        for i, c in enumerate(CASES):
            name, kind, ft, probe, *_r = c
            x = signal(c); y = wavio.read(os.path.join(out, name + "_out.wav"))[1]
            pts = points(c)
            g = [gain(x, y, a, n, fr) for a, n, fr in pts]
            print("inline const int at%d[] = { %s };" % (i, ", ".join(str(a) for a, _, _ in pts)))
            print("inline const int len%d[] = { %s };" % (i, ", ".join(str(n) for _, n, _ in pts)))
            print("inline const float db%d[] = { %s };" % (i, ", ".join("%.3ff" % v for v in g)))
        print("inline const Case cases[] = {")
        for i, (name, kind, ft, probe, shape, f, q, r, thr, extra) in enumerate(CASES):
            print('    { "%s", \'%s\', %g, %g, "%s", %g, %g, %g, %g, %s, %g, %g, %d, at%d, len%d, db%d },' % (
                name, kind, ft, probe, shape, f, q, r, -30 if thr == "auto" else thr, "true" if thr == "auto" else "false",
                extra[0] if extra else 0, extra[1] if extra else 0, len(points((name, kind, ft, probe, shape, f, q, r, thr, extra))), i, i, i))
        print("};")
        print("} // namespace proq3dyn")
