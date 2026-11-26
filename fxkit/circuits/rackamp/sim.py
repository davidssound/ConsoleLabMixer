# Simulació en el temps del circuit ajustat (fit.json), com SansAmpPSA1.process: DK per als díodes, SOS + rails per a la resta
import json, numpy as np
from scipy import signal
from fit import *
FS = 48000
d = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "fit.json"))); P, A, G = unpack(np.array(d["x"]))
def make(k, os_=4):
    fso = FS * os_
    plan = []
    for name, net, kind in build(k, P, A):
        m = net.dk(fso)
        plan.append((name, "dk", m) if kind == "diode" else (name, "sos", sp.ss_to_sos(m, fso), kind))
    return plan
def run(plan, x, in_volts, out_volts, os_=4, clipper="zener3v3"):
    v = signal.resample_poly(x, os_, 1) * in_volts
    I0, Vk = sp.clipper_params(clipper)
    for st in plan:
        if st[1] == "dk": v = sp.run_dk(st[2], v, I0, Vk)
        else:
            v = signal.sosfilt(st[2], v)
            if st[3] is not None: v = sp.rail_clip(v, st[3])
    return signal.resample_poly(v, 1, os_)[: len(x)] / out_volts
def tone(plan, lvl, iv, ov, f=1000.0, n=4800):
    t = np.arange(n) / FS; x = 10 ** (lvl / 20) * np.sin(2 * np.pi * f * t)
    y = run(plan, x, iv, ov)
    seg = slice(n // 2, n); w = np.hanning(n - n // 2)
    mag = lambda s, ff: abs(np.sum(s[seg] * w * np.exp(-2j * np.pi * ff * t[seg])))
    g = 20 * np.log10(mag(y, f) / mag(x, f) + 1e-20)
    thd = 100 * np.sqrt(sum(mag(y, f * h) ** 2 for h in range(2, 6))) / (mag(y, f) + 1e-20)
    return g, thd
