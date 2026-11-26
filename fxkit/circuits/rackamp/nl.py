# La part no lineal: el factor d'entrada (on comença a retallar), el guany de la caixa, i la corba i la distorsió
import sys, json, csv, numpy as np
from sim import *
d = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "fit.json"))); P, A, G = unpack(np.array(d["x"]))
CG = float(sys.argv[1]) if len(sys.argv) > 1 else 0.2
def make_cg(k):
    out = []
    for st in make(k):
        out.append(st)
        if st[0] == "cab2": out.append(("cabgain", "gain", CG))
    return out
def run2(plan, x, iv, ov, os_=4):
    v = signal.resample_poly(x, os_, 1) * iv; I0, Vk = sp.clipper_params("zener3v3"); pk = {}
    for st in plan:
        if st[1] == "dk": v = sp.run_dk(st[2], v, I0, Vk)
        elif st[1] == "gain": v = v * st[2]
        else:
            v = signal.sosfilt(st[2], v)
            if st[3] is not None: v = sp.rail_clip(v, st[3])
        pk[st[0]] = round(float(np.max(np.abs(v[len(v) // 2:]))), 2)
    return signal.resample_poly(v, 1, os_)[: len(x)] / ov, pk
def tone2(plan, lvl, iv, ov, f=1000.0, n=4800):
    t = np.arange(n) / FS; x = 10 ** (lvl / 20) * np.sin(2 * np.pi * f * t)
    y, pk = run2(plan, x, iv, ov)
    seg = slice(n // 2, n); w = np.hanning(n - n // 2)
    mag = lambda s, ff: abs(np.sum(s[seg] * w * np.exp(-2j * np.pi * ff * t[seg])))
    return 20 * np.log10(mag(y, f) / mag(x, f)), 100 * np.sqrt(sum(mag(y, f * h) ** 2 for h in range(2, 6))) / mag(y, f), pk
def threshold(plan, iv, ov):
    small = tone2(plan, -66, iv, ov)[0]; lo, hi = -66.0, 12.0
    for _ in range(12):
        m = 0.5 * (lo + hi)
        if tone2(plan, m, iv, ov)[0] < small - 1.0: hi = m
        else: lo = m
    return 0.5 * (lo + hi)
if __name__ == "__main__":
    ov0 = 10 ** (-G / 20)                                     # (in_volts = 1)
    plan = make_cg(dict(BASE))
    lo, hi = np.log10(0.002), np.log10(2.0)
    for _ in range(10):
        m = 0.5 * (lo + hi); iv = 10 ** m
        if threshold(plan, iv, iv * ov0 * CG) > -9.77: lo = m
        else: hi = m
    iv = 10 ** (0.5 * (lo + hi)); ov = iv * ov0 * CG
    print("cabGain", CG, "in_volts", round(iv, 4), "out_volts", round(ov, 4))
    json.dump({"in_volts": iv, "out_volts": ov, "cab_gain": CG}, open("volts.json", "w"))
    for title, k, path in (("partida (net)", dict(BASE), "2026-11-25_18-23-17_exploracio"), ("a les 12", dict(NOON), "2026-11-25_a_les_12/exploracio")):
        pl = next(r for r in csv.DictReader(open(PLUG + path + "/explore.csv")) if r["name"] == "(ajust de partida)")
        pln = make_cg(k)
        print("==", title)
        for l in (-60, -42, -30, -18, -12, -6, 0, 6):
            g, t, pk = tone2(pln, l, iv, ov)
            print(f"  {l:4} dBFS  model {g:6.1f} dB THD {t:5.1f} %   plugin {float(pl['c_%d' % l]):6.1f} dB THD {float(pl['cthd_%d' % l]):5.1f} %" + (f"   {pk}" if l == 6 else ""))
