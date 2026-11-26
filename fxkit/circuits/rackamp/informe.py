# L'error que queda contra l'AP SansAmp Rack (el posa a la capçalera de Psa1Values.h: err.json, genvalues.py err)
import json, numpy as np
from fit import *
from nl import make_cg, tone2, threshold
d = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "fit.json"))); P, A, G = unpack(np.array(d["x"]))
V = json.load(open("volts.json")); iv, ov = V["in_volts"], V["out_volts"]
def rms(e): return float(np.sqrt(np.mean(np.square(e))))
clean = [small(k, P, A, G, f) - tg for k, f, tg in targets()]
sat = []
for k, f, tg in targets_sat():
    m = small(k, P, A, 0.0, np.r_[f, 1000.0], POST); sat.append(m[:-1] - m[-1] - tg)
sm = [small(k, P, A, G, f) - tg for k, f, tg in targets_small()]
lines = []
lines.append("Error que queda (model menys plugin, en dB, mitjana quadràtica; entre parèntesis, el pitjor):")
lines.append(f"  resposta neta, cada control sol (64 mesures, 20 Hz - 16 kHz): {rms(np.concatenate(clean)):.1f} ({np.max(np.abs(np.concatenate(clean))):.1f})")
lines.append(f"  resposta saturada (a les 12, LOW / HIGH): {rms(np.concatenate(sat)):.1f} ({np.max(np.abs(np.concatenate(sat))):.1f})")
lines.append(f"  guany en petit senyal de cada valor de cada control ({len(sm)} mesures): {rms(np.concatenate(sm)):.1f} ({np.max(np.abs(np.concatenate(sm))):.1f})")
for title, k, path in (("net (DRIVE i CRUNCH a 0, LEVEL al 10)", dict(BASE), "2026-11-25_18-23-17_exploracio"), ("a les 12", dict(NOON), "2026-11-25_a_les_12/exploracio")):
    pl = next(r for r in csv.DictReader(open(PLUG + path + "/explore.csv")) if r["name"] == "(ajust de partida)")
    plan = make_cg(k); eg, et = [], []
    for l in (-60, -30, -18, -6, 0, 6):
        g, t, _ = tone2(plan, l, iv, ov); eg.append(g - float(pl["c_%d" % l])); et.append((t, float(pl["cthd_%d" % l])))
    lines.append(f"  corba a 1 kHz, {title}: {rms(eg):.1f} dB ({np.max(np.abs(eg)):.1f}); THD model / plugin a -18 i 0 dBFS: "
                 f"{et[2][0]:.0f} / {et[2][1]:.0f} %, {et[4][0]:.0f} / {et[4][1]:.0f} %")
json.dump({"text": lines}, open("err.json", "w"), indent=1)
print("\n".join(lines))
