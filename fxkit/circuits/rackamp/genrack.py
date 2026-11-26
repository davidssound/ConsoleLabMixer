# Escriu fxkit/circuits/RackAmpValues.h: els valors de la PSA-1 ajustats amb l'AP SansAmp Rack (fit.json, volts.json,
# err.json), per al RACKAMP
import os, json, sys, numpy as np
from fit import unpack, COMP, SCHEM, CN, KN
here = os.path.dirname(os.path.abspath(__file__))
d = json.load(open(os.path.join(here, "fit.json"))); P, A, G = unpack(np.array(d["x"]))
V = json.load(open(os.path.join(here, "volts.json")))
E = json.load(open(os.path.join(here, "err.json")))
names = {"buzz_c1": "buzzC1", "buzz_c2": "buzzC2", "cr_cin": "crCin", "cr_ra": "crRa", "cr_rb": "crRb", "cr_cb": "crCb", "cr_rf": "crRf",
         "cr_cf": "crCf", "cr_cg": "crCg", "cr_rg": "crRg", "cr_pot": "crPot", "dr_cin": "drCin", "dr_ra": "drRa", "dr_rf": "drRf", "dr_cf": "drCf",
         "dr_rg": "drRg", "dr_pot": "drPot", "c1_r1": "c1R1", "c1_r2": "c1R2", "c1_c2": "c1C2", "c1_r3": "c1R3", "c1_c3": "c1C3", "c1_cf": "c1Cf",
         "c2_r1": "c2R1", "c2_r2": "c2R2", "c2_c1": "c2C1", "c2_c2": "c2C2", "u4b_cap": "u4bCap", "t_lr": "tLr", "t_lc1": "tLc1", "t_lc2": "tLc2",
         "t_l1": "tL1", "t_lw": "tLw", "t_hc": "tHc", "t_hc1": "tHc1", "t_hw": "tHw", "pu_c1": "puC1", "pu_c2": "puC2", "pu_r": "puR"}
tn = {"pre_amp": "aPre", "buzz": "aBuzz", "crunch": "aCrunch", "drive": "aDrive", "low": "aLow", "high": "aHigh", "level": "aLevel"}
pt = np.r_[0, np.cumsum(np.abs(A["punch"]))]; pt = pt / pt[-1]
L = ["// RackAmpValues.h - Els valors de la PSA-1 (Psa1Circuit.h) per al RACKAMP: ajustats amb l'AP SansAmp Rack (Audiopunks",
     "// amb Tech 21, mode PSA-1), mesurat amb fxprobe (M32Emu: \"FxProbe mesures/AP SansAmp Rack\").",
     "// GENERAT per rackamp/genrack.py (l'ajust: rackamp/fit.py i nl.py; vegeu fxkit/circuits/README.md). No el toquis a mà.",
     "//", "// S'han ajustat: els valors de les zones de l'esquema que no es veien (i, amb més fre, els del LOW / HIGH i el PUNCH),",
     "// la corba de cada control, les escales d'entrada i sortida i el guany de la caixa. Cada component: el de l'esquema",
     "// multiplicat per (x n).", "//"]
L += ["// " + t for t in E["text"]]
L += ["#pragma once", "", "namespace fxkit::circuit::psa1 {", "", "inline const Psa1Values& rackAmp()", "{", "    static const Psa1Values v = []", "    {", "        Psa1Values r;"]
L.append(f"        r.inVolts = {V['in_volts']:.6g}; r.outVolts = {V['out_volts']:.6g}; r.cabGain = {V['cab_gain']:.6g};")
for n in CN:
    tag = "esquema" if n in SCHEM else "esbós"
    L.append(f"        r.{names[n]} = {P[n]:.6g};    // {COMP[n]:.3g} x {P[n] / COMP[n]:.2f} ({tag})")
for n in KN:
    if n == "punch": continue
    L.append(f"        r.{tn[n]} = {A[n]:.6g};")
L.append("        r.punchTable = true;")
L.append("        r.punch = { " + ", ".join(f"{v:.6g}" for v in pt) + " };")
L += ["        return r;", "    }();", "    return v;", "}", "", "} // namespace fxkit::circuit::psa1"]
out = os.environ.get("RACKAMP_VALUES", os.path.join(here, "../RackAmpValues.h"))
open(out, "w").write("\n".join(L) + "\n")
print("fet:", out)
