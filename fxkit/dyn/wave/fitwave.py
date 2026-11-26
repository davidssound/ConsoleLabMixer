# Ajust del Wave Designer (fxkit/dyn/WaveDesigner.h) al Smack Attack: el guany en el temps a ràfegues i cops
import ctypes, json, sys, numpy as np
from scipy.io import wavfile
from scipy.optimize import least_squares
import envol
# (abans: clang++ -std=c++20 -O3 -shared -fPIC -I ../.. wavelib.cpp -o wavelib.dylib)
import os
lib = ctypes.CDLL(os.path.join(os.path.dirname(os.path.abspath(__file__)), "wavelib.dylib"))
D = ctypes.POINTER(ctypes.c_double); Fp = ctypes.POINTER(ctypes.c_float)
lib.run.argtypes = [D, Fp, Fp, ctypes.c_int, ctypes.c_double, ctypes.c_double]
_, x = wavfile.read(os.path.join(envol.DIR, "prova.wav")); x = np.ascontiguousarray(x.astype(np.float32))
NAMES = ["attTau", "attPos", "attNeg", "attCap", "offPos", "offNeg", "susTau", "susPos", "susNeg", "susCap", "envRel", "envSmooth"]
# (el punt de partida: els valors de WaveDesignerParams, a WaveDesigner.h)
P0 = np.array([0.015529, 0.71324, 4.0293, 22.976, 1.5185, -0.55752, 1.0777, 0.69832, 1.1679, 40.161, 0.0099825, 0.00022288])
CASES = [(a, 0) for a in (-100, -50, 50, 100)] + [(0, s) for s in (-100, -50, 50, 100)]
TARGET = {c: envol.gains(f"sa_a{c[0]}_s{c[1]}.wav") for c in CASES}
def model(p, a, s):
    y = np.zeros_like(x)
    lib.run(p.ctypes.data_as(D), x.ctypes.data_as(Fp), y.ctypes.data_as(Fp), len(x), a, s)
    wavfile.write("_m.wav", 48000, y); return envol.gains("_m.wav")
def resid(q):
    p = P0 * np.exp(q)
    r = []
    for c in CASES:
        m = model(p, *c); t = TARGET[c]
        for k in t:
            e = np.array(m[k]) - np.array(t[k])
            if k.startswith("cop") and c[0] != 0: e = e[:6]           # (la cua dels cops amb l'ATTACK: el Smack hi fa coses pròpies)
            r.append(e)
    return np.concatenate(r)
if __name__ == "__main__":
    q0 = np.zeros(len(P0))
    print("inici rms", np.sqrt(np.mean(resid(q0) ** 2)))
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 60
    if n > 0:
        sol = least_squares(resid, q0, bounds=(-2.5, 2.5), max_nfev=n, x_scale=0.2, diff_step=0.02)
        p = P0 * np.exp(sol.x)
        print("final rms", np.sqrt(np.mean(sol.fun ** 2)))
        for nm, v in zip(NAMES, p): print(f"  {nm} = {v:.5g}")
        json.dump(dict(zip(NAMES, p.tolist())), open("wave_fit.json", "w"), indent=1)
