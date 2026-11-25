# referencies.py - Les referències de la prova "PSA-1 (circuit)" de mixer_tests: guany (dB) i THD (%, harmònics 2-5)
# del model de Python (sansamp_psa1.py) a 48 kHz, amb un to de 24000 mostres (es mira el final, 9600 mostres). Per
# tornar-les a treure si canvia el model: python3 referencies.py
import sys, numpy as np
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sansamp_psa1 as sp
fs = 48000
def meas(k, f, lvl, n=24000, m=9600):
    a = sp.SansAmpPSA1(fs, **k)
    t = np.arange(n) / fs; x = 10 ** (lvl / 20) * np.sin(2 * np.pi * f * t); y = a.process(x)
    tt = t[n - m:]; w = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(m) / (m - 1))
    mag = lambda s, ff: abs(np.sum(s[n - m:] * w * np.exp(-2j * np.pi * ff * tt)))
    g = 20 * np.log10(mag(y, f) / mag(x, f)); thd = 100 * np.sqrt(sum(mag(y, f * h) ** 2 for h in range(2, 6))) / mag(y, f)
    return round(g, 2), round(thd, 1)
noon = dict(pre_amp=5, buzz=5, punch=5, crunch=5, drive=5, low=5, high=5, level=5)
hot = dict(noon, pre_amp=10, drive=10)
clean = dict(noon, crunch=0, drive=0, level=10)
tone = dict(clean, low=0, high=10)
for name, k in (("noon", noon), ("hot", hot), ("clean", clean), ("tone", tone)):
    out = []
    for f, l in ((1000, -40), (1000, -18), (1000, 0), (100, -40), (3000, -40), (8000, -40)):
        out.append((f, l, *meas(k, f, l)))
    print(name, out)
