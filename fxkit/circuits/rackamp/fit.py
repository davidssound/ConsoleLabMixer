# Ajust del model de l'esquema (sansamp_psa1.py) a l'AP SansAmp Rack (mode PSA-1), en petit senyal:
#  - els valors que l'esquema no dona (ESBÓS / ESTIMAT): multiplicadors de cada component
#  - la corba de cada control (knob 0..10 -> posició del potenciòmetre): pos = (e^(a·k/10) - 1) / (e^a - 1)
#  - un guany global (dB)
import sys, csv, json, numpy as np
from scipy.optimize import least_squares
import os; sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../psa1"))   # sansamp_psa1.py
import sansamp_psa1 as sp
Net = sp.Net
F = np.array([31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 12500, 16000])
KN = ["pre_amp", "buzz", "punch", "crunch", "drive", "low", "high", "level"]
COMP = {  # nom: valor de l'esquema (o de l'esbós)
 "buzz_c1": 22e-9, "buzz_c2": 22e-9,
 "cr_cin": 2.2e-6, "cr_ra": 100e3, "cr_rb": 10e3, "cr_cb": 10e-9, "cr_rf": 330e3, "cr_cf": 220e-12, "cr_cg": 10e-9, "cr_rg": 3.3e3, "cr_pot": 100e3,
 "dr_cin": 47e-9, "dr_ra": 100e3, "dr_rf": 330e3, "dr_cf": 220e-12, "dr_rg": 3.3e3, "dr_pot": 100e3,
 "c1_r1": 22e3, "c1_r2": 10e3, "c1_c2": 47e-9, "c1_r3": 22e3, "c1_c3": 560e-12, "c1_cf": 10e-9,
 "c2_r1": 33e3, "c2_r2": 33e3, "c2_c1": 1e-9, "c2_c2": 2.2e-9,
 "u4b_cap": 100e-9,
 "t_lr": 10e3, "t_lc1": 22e-9, "t_lc2": 22e-9, "t_l1": 10e3, "t_lw": 10e3, "t_hc": 10e-9, "t_hc1": 10e-9, "t_hw": 1e3,
 "pu_c1": 22e-9, "pu_c2": 22e-9, "pu_r": 1e3,
}
SCHEM = {"t_lr", "t_lc1", "t_lc2", "t_l1", "t_lw", "t_hc", "t_hc1", "t_hw", "pu_c1", "pu_c2", "pu_r"}
CN = list(COMP)
PT = 11
def table(k, t):
    """taula monòtona: t = increments (>= 0) normalitzats -> posició 0..1"""
    c = np.r_[0, np.cumsum(np.abs(t))]; c = c / c[-1]
    return np.interp(np.clip(k, 0, 10), np.linspace(0, 10, PT), c)
def taper(k, a):
    k = np.clip(k, 0, 10) / 10.0
    return k if abs(a) < 1e-6 else (np.exp(a * k) - 1) / (np.exp(a) - 1)
def build(k, P, A):
    """k: controls 0..10; P: valors dels components; A: corba de cada control. Torna la llista d'etapes."""
    q = {n: (table(k[n], A[n]) if isinstance(A[n], (list, np.ndarray)) else taper(k[n], A[n])) for n in KN}
    def st_preamp():
        s = Net(); s.c("in", "a", 100e-9); s.r("a", "p3", 1e3); s.pot("p3", "w", "p1", 100e3, 1 - q["pre_amp"])
        s.r("p1", "out", 47e3); s.r("w", "s", 1e3); s.opamp("gnd", "s", "out"); s.r("s", "out", 100e3); s.c("s", "out", 100e-12); s.diode("s", "out"); return s
    def st_buzz():
        s = Net(); s.c("in", "a", 2.2e-6); s.r("a", "p3", 10e3); s.pot("p3", "w", "p1", 100e3, 1 - q["buzz"])
        s.c("p3", "w", P["buzz_c1"]); s.c("w", "p1", P["buzz_c2"]); s.r("w", "s", 10e3); s.r("p1", "out", 10e3)
        s.opamp("gnd", "s", "out"); s.r("s", "out", 100e3); s.c("s", "out", 300e-12); s.diode("s", "out"); return s
    def st_punch():
        s = Net(); s.c("in", "n", 2.2e-6); s.r("n", "p3", 1e3); s.r("n", "s", 100e3); s.pot("p3", "w", "p1", 100e3, 1 - q["punch"])
        s.c("p3", "p1", P["pu_c1"]); s.c("w", "s", P["pu_c2"]); s.r("p1", "out", P["pu_r"]); s.opamp("gnd", "s", "out")
        s.r("s", "out", 100e3); s.c("s", "out", 300e-12); s.diode("s", "out"); return s
    def st_crunch():
        s = Net(); s.c("in", "a", P["cr_cin"]); s.r("a", "gnd", P["cr_ra"]); s.r("a", "b", P["cr_rb"]); s.c("b", "gnd", P["cr_cb"])
        s.opamp("b", "m", "out"); s.r("m", "out", P["cr_rf"]); s.c("m", "out", P["cr_cf"]); s.c("m", "g", P["cr_cg"]); s.r("g", "r", P["cr_rg"])
        s.pot("r", "gnd", "gnd", P["cr_pot"], 1 - q["crunch"]); return s
    def st_drive():
        s = Net(); s.c("in", "a", P["dr_cin"]); s.r("a", "gnd", P["dr_ra"]); s.opamp("a", "m", "out")
        s.r("m", "out", P["dr_rf"]); s.c("m", "out", P["dr_cf"]); s.r("m", "r", P["dr_rg"]); s.pot("r", "gnd", "gnd", P["dr_pot"], 1 - q["drive"]); return s
    def st_cab1():
        s = Net(); s.r("in", "m", P["c1_r1"]); s.r("m", "t", P["c1_r2"]); s.c("t", "gnd", P["c1_c2"])
        s.r("m", "x", P["c1_r3"]); s.c("x", "gnd", P["c1_c3"]); s.c("m", "out", P["c1_cf"]); s.opamp("x", "out", "out"); return s
    def st_cab2():
        s = Net(); s.r("in", "m", P["c2_r1"]); s.r("m", "x", P["c2_r2"]); s.c("x", "gnd", P["c2_c1"]); s.c("m", "out", P["c2_c2"]); s.opamp("x", "out", "out"); return s
    def st_tone():
        s = Net(); s.c("in", "t", 100e-9); s.r("t", "l3", P["t_lr"]); s.pot("l3", "lw", "l1", 100e3, 1 - q["low"])
        s.c("l3", "lw", P["t_lc1"]); s.c("lw", "l1", P["t_lc2"]); s.r("l1", "gnd", P["t_l1"]); s.r("lw", "s", P["t_lw"])
        s.c("t", "h3", P["t_hc"]); s.pot("h3", "hw", "h1", 100e3, 1 - q["high"]); s.c("h1", "gnd", P["t_hc1"]); s.r("hw", "s", P["t_hw"])
        s.opamp("gnd", "s", "out"); s.r("s", "out", 100e3); s.c("s", "out", 300e-12); return s
    def st_level():
        s = Net(); s.c("in", "a", 2.2e-6); s.r("a", "L", 100e3); s.pot("L", "w", "top", 100e3, q["level"])
        s.r("w", "gnd", 4.7e3); s.r("top", "F", 10e3); s.opamp("L", "F", "out"); s.r("F", "out", 100e3); s.c("F", "out", 100e-12); return s
    def st_post():
        s = Net(); s.c("in", "g", 100e-9); s.c("g", "h", 10e-9); s.r("h", "gnd", 6.2e3); s.c("h", "j", 22e-9)
        s.r("g", "j", 22e3); s.r("j", "k", 100e3); s.r("k", "gnd", 1e6); s.c("k", "q", 10e-9); s.r("q", "gnd", 100e3); s.c("k", "gnd", 300e-12)
        s.opamp("k", "m", "out"); s.r("m", "out", 10e3); s.c("m", "out", P["u4b_cap"]); s.r("m", "z", 10e3); s.c("z", "sw", 2.2e-6); s.r("sw", "gnd", 1e6); return s
    return [("input", sp.st_input(), None), ("pre_amp", st_preamp(), "diode"), ("buzz", st_buzz(), "diode"), ("punch", st_punch(), "diode"),
            ("crunch", st_crunch(), sp.TLC_RAIL), ("drive", st_drive(), sp.TLC_RAIL), ("cab1", st_cab1(), sp.TLC_RAIL), ("cab2", st_cab2(), sp.TLC_RAIL),
            ("tone", st_tone(), sp.TL072_RAIL), ("level", st_level(), sp.TL072_RAIL), ("post", st_post(), sp.TL072_RAIL), ("output", sp.st_output(), None)]
POST = ("cab1", "cab2", "tone", "level", "post", "output")
def small(k, P, A, gdb, f=F, only=None):
    h = np.ones(len(f), complex)
    for name, net, _ in build(k, P, A):
        if only is None or name in only: h *= net.analog_response(np.asarray(f))
    return 20 * np.log10(np.abs(h) + 1e-30) + gdb
import os
# les mesures de fxprobe: PSA1_MESURES o, per defecte, la carpeta de M32Emu al costat del mesclador
PLUG = os.environ.get("PSA1_MESURES", os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../../M32Emu/FxProbe mesures/AP SansAmp Rack/"))
NAMES = {"Pre-Amp": "pre_amp", "Buzz": "buzz", "Punch": "punch", "Crunch": "crunch", "Drive": "drive", "Low": "low", "High": "high", "Level": "level"}
BASE = dict(pre_amp=5, buzz=5, punch=5, crunch=0, drive=0, low=5, high=5, level=10)
def targets():
    T = []
    for x in csv.DictReader(open(PLUG + "2026-11-25_18-23-17_exploracio/explore.csv")):
        nm = x["name"].replace("PSA-1 1: ", "")
        if nm not in NAMES or float(x["thd_1000"] or 0) > 0.5: continue
        v = float(x["value"]); k = dict(BASE); k[NAMES[nm]] = 10 * v
        g = np.array([float(x[f"g_{f:g}"]) for f in F])
        if g[5] < -60: continue
        T.append((k, F, g))
    # la resposta sencera de la mesura de partida (a -30 dBFS, neta)
    fr, gr = [], []
    for r in csv.DictReader(open(PLUG + "2026-11-25_18-22-51/response.csv")):
        if float(r["level_dBFS"]) == -30.0 and 25 <= float(r["freq_Hz"]) <= 18000: fr.append(float(r["freq_Hz"])); gr.append(float(r["gain_L_dB"]))
    T.append((dict(BASE), np.array(fr), np.array(gr)))
    return T
NOON = dict(pre_amp=5, buzz=5, punch=5, crunch=5, drive=5, low=5, high=5, level=5)
def targets_small():
    """el guany en petit senyal a 1 kHz (la corba de -66 a -60 dBFS, neta) de cada valor de cada control, a les 12 i de partida"""
    T = []
    for path, base in (("2026-11-25_a_les_12/exploracio", NOON), ("2026-11-25_18-23-17_exploracio", BASE)):
        for x in csv.DictReader(open(PLUG + path + "/explore.csv")):
            nm = x["name"].replace("PSA-1 1: ", "")
            if nm not in NAMES and not nm.startswith("(ajust"): continue
            if not x.get("c_-60"): continue
            if max(float(x["cthd_-66"] or 0), float(x["cthd_-60"] or 0)) > 1.0: continue
            g = np.mean([float(x["c_-66"]), float(x["c_-63"]), float(x["c_-60"])])
            if g < -60: continue
            k = dict(base)
            if nm in NAMES: k[NAMES[nm]] = 10 * float(x["value"])
            T.append((k, np.array([1000.0]), np.array([g])))
    return T
def targets_sat():
    """saturat (a les 12): la resposta és la de les etapes de després del DRIVE (relativa a 1 kHz)"""
    T = []
    for x in csv.DictReader(open(PLUG + "2026-11-25_a_les_12/exploracio/explore.csv")):
        nm = x["name"].replace("PSA-1 1: ", "")
        if nm not in ("Low", "High", "(ajust de partida)"): continue
        v = float(x["value"]); k = dict(NOON)
        if nm in NAMES: k[NAMES[nm]] = 10 * v
        g = np.array([float(x[f"g_{f:g}"]) for f in F]); T.append((k, F, g - g[5]))
    fr, gr = [], []
    for r in csv.DictReader(open(PLUG + "2026-11-25_a_les_12/mesura/response.csv")):
        if float(r["level_dBFS"]) == -18.0 and 25 <= float(r["freq_Hz"]) <= 18000: fr.append(float(r["freq_Hz"])); gr.append(float(r["gain_L_dB"]))
    fr, gr = np.array(fr), np.array(gr); T.append((dict(NOON), fr, gr - np.interp(1000.0, fr, gr)))
    return T
NA = len(CN) + len(KN)
def unpack(x):
    P = {n: COMP[n] * 10 ** x[i] for i, n in enumerate(CN)}
    A = {n: x[len(CN) + i] for i, n in enumerate(KN)}
    A["punch"] = np.array(x[NA + 1: NA + 1 + PT - 1])
    return P, A, x[NA]
def resid(x, T, reg=0.15, TS=()):
    P, A, g = unpack(x)
    out = []
    for k, f, tg in TS:                                        # saturat: només les etapes de després del DRIVE, relatiu a 1 kHz
        m = small(k, P, A, 0.0, np.r_[f, 1000.0], POST); m = m[:-1] - m[-1]
        w = np.where(tg < -45, 0.3, 1.0)
        out.append(w * (m - tg))
    for k, f, tg in T:
        m = small(k, P, A, g, f)
        w = np.where(tg < -45, 0.3, 1.0)                      # (el que és molt avall pesa menys)
        out.append(w * (m - tg))
    w = np.array([3.0 if n in SCHEM else 1.0 for n in CN])     # (els de l'esquema, amb més fre que els de l'esbós)
    out.append(reg * 20 * w * x[:len(CN)])                     # (que no s'allunyi gaire de l'esquema: 1 = 20 dB per dècada)
    return np.concatenate(out)
if __name__ == "__main__":
    T = targets() + targets_small(); TS = targets_sat()
    x0 = np.zeros(NA + 1 + PT - 1); x0[NA] = -10.0; x0[NA + 1:] = 0.1
    import os
    if os.path.exists("fit.json") and "--de-nou" not in sys.argv:
        old = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "fit.json")))["x"]
        if len(old) == len(x0): x0 = np.array(old)
        else:                                                  # (l'ajust d'abans: els components que hi eren i la resta a l'esquema)
            o = dict(zip(list(json.load(open("fit.json"))["P"]), old))
            for i, n in enumerate(CN): x0[i] = o.get(n, 0.0)
            x0[len(CN):NA] = old[len(old) - 1 - len(KN):len(old) - 1]; x0[NA] = old[-1]
    lo = np.r_[-1.0 * np.ones(len(CN)), -8 * np.ones(len(KN)), -80, 0.001 * np.ones(PT - 1)]; hi = np.r_[1.0 * np.ones(len(CN)), 8 * np.ones(len(KN)), 40, 1 * np.ones(PT - 1)]
    r0 = resid(x0, T, 0.15, TS); print("inici rms", np.sqrt(np.mean(r0 ** 2)), len(T), "mesures")
    sol = least_squares(resid, x0, args=(T, 0.15, TS), bounds=(lo, hi), x_scale=0.3, max_nfev=int(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1].isdigit() else 60, verbose=1)
    P, A, g = unpack(sol.x)
    print("final rms", np.sqrt(np.mean(sol.fun ** 2)))
    json.dump({"P": P, "A": {n: (v.tolist() if isinstance(v, np.ndarray) else v) for n, v in A.items()}, "g": g, "x": sol.x.tolist()}, open("fit.json", "w"), indent=1)
    for n in CN: print(f"  {n:8} {COMP[n]:10.3g} -> {P[n]:10.3g}  (x{P[n] / COMP[n]:.2f})")
    for n in KN: print(f"  corba {n:8} a = {np.round(A[n], 2)}")
    print("  guany", g)
