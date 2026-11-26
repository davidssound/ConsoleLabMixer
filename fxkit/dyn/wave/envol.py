# El guany (dB) en el temps de cada ràfega i de cada cop: envolupant de la sortida / envolupant de l'entrada (Hilbert)
import json, os, sys, numpy as np
from scipy.io import wavfile
from scipy.signal import hilbert
fs = 48000
# les gravacions: WAVE_RENDERS o, per defecte, la carpeta de M32Emu al costat del mesclador
DIR = os.environ.get("WAVE_RENDERS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../../M32Emu/FxProbe mesures/Smack Attack Mono/renders_2026-11-25"))
marks = json.load(open(os.path.join(DIR, "marques.json")))
_, x = wavfile.read(os.path.join(DIR, "prova.wav")); x = x.astype(np.float64)
ex = np.abs(hilbert(x))
TB = [0.5, 1, 2, 3, 5, 8, 12, 20, 35, 60, 100, 200, 400]     # ms des de l'inici de la ràfega
TH = [1, 3, 5, 10, 20, 40, 80, 150, 250]                        # ms des de l'inici del cop
def gains(path):
    _, y = wavfile.read(path if os.path.exists(path) else os.path.join(DIR, path)); y = y[:, 0] if y.ndim > 1 else y
    ey = np.abs(hilbert(y.astype(np.float64)))
    out = {}
    seen = {}
    for label, start, n in marks:
        if label == "silenci": continue
        seen[label] = seen.get(label, 0) + 1
        if label.startswith("cop") and seen[label] != 2: continue      # (el segon cop de cada nivell)
        ts = TB if label.startswith("rafega") else TH
        row = []
        for t in ts:
            i = start + int(t * fs / 1000)
            w = slice(max(start, i - 12), i + 12)
            row.append(20 * np.log10(np.mean(ey[w]) / max(np.mean(ex[w]), 1e-12)))
        out[label] = row
    return out
if __name__ == "__main__":
    for p in sys.argv[1:]:
        g = gains(p)
        print("==", p)
        for k, v in g.items(): print(f"  {k:10}", " ".join(f"{a:+6.1f}" for a in v))
    print("ràfegues: ms", TB); print("cops: ms", TH)
