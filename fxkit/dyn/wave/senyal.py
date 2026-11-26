# (es fa passar pel plugin amb: "Console Lab Mixer" --render "Smack Attack Mono" prova.wav sa_a100_s0.wav "Attack=100" "Sustain=0")
# El senyal de prova per a un modelador de transitoris (48 kHz, mono, float32)
#   A: ràfegues d'1 kHz (0,5 s) a -30, -18 i -6 dBFS, amb 0,4 s de silenci abans
#   B: cops (150 Hz que s'apaga amb tau 60 ms) a -12 i -24 dBFS de pic, 3 de cada, cada 0,6 s
import numpy as np
from scipy.io import wavfile
fs = 48000
parts, marks = [], []
t0 = 0
def add(x, label):
    global t0
    marks.append((label, t0, len(x))); parts.append(x); t0 += len(x)
for lvl in (-30, -18, -6):
    add(np.zeros(int(0.4 * fs)), "silenci")
    n = int(0.5 * fs); t = np.arange(n) / fs
    add(10 ** (lvl / 20) * np.sin(2 * np.pi * 1000 * t), f"rafega{lvl}")
add(np.zeros(int(0.4 * fs)), "silenci")
for lvl in (-12, -24):
    for k in range(3):
        n = int(0.6 * fs); t = np.arange(n) / fs
        add(10 ** (lvl / 20) * np.sin(2 * np.pi * 150 * t) * np.exp(-t / 0.06), f"cop{lvl}")
x = np.concatenate(parts).astype(np.float32)
wavfile.write("prova.wav", fs, x)
import json; json.dump(marks, open("marques.json", "w"))
print(len(x) / fs, "s")
