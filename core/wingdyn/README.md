# wingdyn: els models de dinàmica dels llocs GATE i COMP de la WING

Cada canal té dos llocs de dinàmica: el GATE (al processat per defecte, `proc` "GEDI", abans de l'EQ) i el COMP
(després de l'EQ). A cada un s'hi pot carregar qualsevol dels 32 models (manual 11.2). Els busos, mains i matrius
només tenen el COMP. Aquí hi ha un fitxer per model, amb:

- el codi de la memòria (`mdl` de `ch/N/gate` o `ch/N/dyn`) i el nom;
- els paràmetres (clau, nom, rang i valor per defecte);
- la conversió al processador propi (`NativeCfg`: gate/expansor/ducker, compressor, limitador, bandes d'EQ dinàmica, guany
  i mix).

**Codis i claus:** tots són els de les memòries reals `tests/data/wing_dyn_models.snap` (tots els models, dos a cada
canal) i `tests/data/wing_dyn_options.snap` (les opcions que faltaven), de WING Edit 3.3.4. Els valors per defecte
també en surten. Hi ha proves que comproven que les claus de cada model siguin exactament les de la memòria i que
cada valor d'opció de les memòries sigui una opció del model. Tots els models porten MIX i GAIN.

Alguns valors són un número o una opció, desats com a text: el RELEASE del SOUL Bus ("AUTO" o els segons, "0.6") i
els RECOVERY de l'Even Comp/Lim ("A1", "A2" o els ms, "200"). A la pantalla, el potenciòmetre fa els números fins al
85 % del recorregut i les opcions al final.

- El **WING Gate** al lloc GATE i el **WING Compressor** al lloc COMP van pel camí de sempre (`WingModel.h`: `gateOf`,
  `dynOf`). El WING Gate amb MIX o GAIN també va pel processador propi, perquè el camí de sempre no en fa.
- `Model::setDynModel ("ch/1/dyn", "LA")` canvia el model: es queden `on`, `mix` i `gain`, i la resta de claus són
  les del model nou, amb els valors per defecte.
- El 76 Limiter Amp i el LA Leveler fan servir `Classic.h`, el mateix que el *VINTAGE* (mesurat amb l'UADx 1176LN i el
  LA-2A Gray). La resta és una aproximació a partir del manual: cal mesurar-los per afinar-los.
- **Circuits de Console Lab** (`Circuits.h`): dos models més del desplegable GATE / COMP, fets a partir de l'esquema
  de l'aparell. Tenen els controls (i les claus) del model de la WING del mateix aparell, que són els del plugin: el
  LA-2A (circuit) els del LA Leveler i el 1176 (circuit) els del 76 Limiter Amp, amb el MIX (compressió en paral·lel;
  al 1176, el sec va retardat les mateixes 31 mostres que el circuit) i el GAIN.
  **A la memòria (.snap) es desen com aquest model de la WING**, amb els seus valors, i una marca nostra fora d'`ae_data`
  (`"consolelab": { "ch": { "1": { "dyn": "LA2A-C" } } }`) diu que el lloc sona amb el circuit (`Model::setLabModel`,
  `labModel`). La WING i WING Edit hi veuen un LA Leveler o un 76 Limiter Amp. SUPOSICIÓ: que la marca no els molesta
  (no ho hem provat); si WING Edit desa la memòria, la perd i el lloc torna a sonar amb el model de la WING. La marca
  només val si el lloc encara té el model del circuit; triar un altre model la treu. Si no hi ha cap circuit, la
  memòria no porta la marca (es desa igual que s'ha obert). Per mesurar-los: `fx_compare --dyn LA2A-C` /
  `--dyn 1176-C`; a FxProbe són al grup "Console Lab · Circuits" (vincles `CIRCUIT:...`).

  | Codi | Model | Controls | Fitxer | Notes |
  |---|---|---|---|---|
  | `LA2A-C` | LA-2A (circuit) | Els del LA Leveler: LA GAIN, PEAK REDUCTION (0-100), LIMIT / COMPRESS, MIX, GAIN | `La2aCircuit.h` | Esquema Teletronix C-10953 (1968, `Esquemes/la2a_1968.jpg`): T1, divisor R6 / LDR / R1, cadena lateral d'abans del GAIN (R2, V3, V4) que encén el panell EL amb alterna, LDR de CdS (generació i recombinació, amb una part lenta), V1/V2 i T2. Constants que l'esquema no dona (forma dels potenciòmetres, llum del panell, temps de la LDR) ajustades amb l'UADx LA-2A Gray (22-11-2026). |
  | `1176-C` | 1176 (circuit) | Els del 76 Limiter Amp: INPUT, OUTPUT (-48..0 dB), ATTACK, RELEASE (1-7), RATIO 4 / 8 / 12 / 20 / ALL, MIX, GAIN | `Fet1176Circuit.h` | FET/RACK D (clon del 1176LN Rev D, esquema FET_RACK_D_v1.11): traducció d'`Esquemes/fet_rack_d.py`. FET de llei quadràtica (trim Linearity a 0,5), divisor de RATIO, biaix del rectificador, xarxa R54/C27/C22 (Euler implícit), a 4x (filtres de 128 punts, 0,66 ms de retard). INPUT i OUTPUT de la WING es tradueixen al guany del circuit perquè, a cada posició, el llindar i el guany siguin els de l'UADx 1176LN (les taules del 76 Limiter Amp, `fet76Levels`): és una tria nostra, l'esquema no diu com és el potenciòmetre. La resta (relació, temps, colze, distorsió) és del circuit; no mesurat contra cap plugin. |

  LA-2A (circuit) contra l'UADx LA-2A Gray: corba estàtica a 1 kHz, 0,2-0,4 dB (PEAK 20 a 100); de 50 Hz a 10 kHz,
  0,3-0,9 dB; LIMIT 8,6:1 (plugin 8,8:1); atac (63 %) igual; distorsió dels greus comprimint, 1,7 % (plugin 2,0 %) a
  50 Hz. No fa igual: l'alliberament (el plugin torna més de pressa com més reducció: 185 / 135 / 100 ms al 63 % a PEAK
  30 / 50 / 80; el nostre, 136 / 153 / 176 ms) ni la compressió de més quan la sortida del plugin satura (> +6 dBFS).
  SUPOSICIÓ: a l'esquema no es veu bé on va el commutador LIMIT / COMPRESS (SW3, R7): hem suposat que en LIMIT una part
  del senyal d'abans de la cèl·lula va a la cadena lateral (dona el que mesura el plugin).

| Codi | Model | Mena | So | Fitxer | Claus | Notes |
|---|---|---|---|---|---|---|
| `COMP` | WING Compressor | compressor | sí | `WingComp.h` | mix, gain, thr, ratio, knee, det, att, hld, rel, env, auto | Al lloc COMP fa servir el camí de sempre (WingModel.h, dynOf); al lloc GATE, aquesta conversió. |
| `EXP` | WING Expander | porta/expansor | sí | `WingExp.h` | mix, gain, thr, ratio, knee, det, att, hld, rel, env, auto | Expansor cap avall, amb els controls del WING Compressor (sense RANGE: fins a 80 dB). |
| `GATE` | WING Gate/Expander | porta/expansor | sí | `WingGate.h` | mix, gain, thr, range, ratio, att, hld, rel, acc | Al lloc GATE fa servir el camí de sempre (WingModel.h, gateOf), si MIX és 100 i GAIN 0; si no, aquesta conversió. |
| `DEQ` | Dynamic EQ | EQ dinàmica | sí | `DynEq.h` | mix, gain, thr, ratio, att, rel, g, f, q, filt, mode | Una banda d'EQ dinàmica (com la Triple DEQ): GAIN negatiu + ABOVE (mode "high") = compressor de banda; "low" = per sota del llindar. |
| `DEQ2` | Dual Dynamic EQ | EQ dinàmica | sí | `DualDynEq.h` | mix, gain, 1-thr, 1-ratio, 1-att, 1-rel, 1-g, 1-f, 1-q, 1-filt, 1-mode, 2-thr, 2-ratio, 2-att, 2-rel, 2-g, 2-f, 2-q, 2-filt, 2-mode | Dues bandes d'EQ dinàmica (com la Triple DEQ): GAIN negatiu + ABOVE (mode "high") = compressor de banda; "low" = per sota del llindar. |
| `ONEC` | One Knob Compressor | compressor | sí | `OneKnob.h` | mix, gain, gr, dag | Aproximació: GR (0-10) baixa el llindar i puja la relació; temps automàtics (aquí fixos, amb alliberament en dues etapes); |
| `LMT` | Listen Mic Toolkit | compressor | sí | `Lmt.h` | mix, gain, tspd, trans, tgain, ton, comp, cgain, con | Aproximació: el compressor (COMP 0-10: com més alt, més llindar avall) és un limitador de talkback molt dur; |
| `E88C` | Even 88 Comp | compressor | sí | `Even88Comp.h` | mix, gain, knee, thr, thrpull, ratio, att, rel | -20 (THRPULL): el llindar 20 dB més avall; KNEE SOFT/HARD; ATTACK FAST/SLOW. |
| `B160` | BDX 160 Comp | compressor | sí | `Bdx160.h` | mix, gain, thr, comp | VCA de colze dur; l'atac i l'alliberament de l'original depenen del senyal (aquí fixos). |
| `B560` | BDX 560 Easy | compressor | sí | `Bdx560.h` | mix, gain, easy, thr, ratio | EASY = colze tou. RATIO negatiu: com més fort, més fluix. |
| `D241C` | DRAW MORE Comp | compressor | sí | `DrawMoreComp.h` | mix, gain, thr, ratio, att, rel, lim, lrel, auto | Compressor de colze tou (la relació plena 10 dB per sobre del llindar) i un limitador de pic després |
| `RED3` | RED3 Compressor | compressor | sí | `Red3.h` | mix, gain, thr, ratio, att, rel, auto | VCA transparent; AUTO: alliberament en dues etapes. |
| `9000C` | SOUL 9000 | compressor | sí | `Soul9000.h` | mix, gain, thr, ratio, fast, rel, peak | Corba i atac mesurats amb l'UADx SSL E Channel Strip (vegeu soul9000Make). |
| `SBUS` | SOUL Bus Comp | compressor | sí | `SoulBus.h` | mix, gain, thr, ratio, att, rel | Compressor de bus (SSL G). Colze gairebé dur i relació nominal, com l'UADx SSL G Bus Compressor mesurat. |
| `ECL33` | Even Comp/Lim | compressor | sí | `EvenCompLim.h` | mix, gain, con, cthr, ratio, crec, cfast, cgain, lon, lthr, lrec, lfast | Compressor i limitador. RECOVERY A1: de 40 a 800 ms; A2: de 150 a 1500 ms (aquí, alliberament en dues etapes); |
| `BLISS` | Eternal Bliss | compressor | sí | `EternalBliss.h` | mix, gain, thr, ratio, att, rel, afast, alog, glon, glim | RATIO negatiu: com més fort, més fluix. ANTI LOG: alliberament lineal. (AUTO FAST i GR LIMIT encara no.) |
| `76LA` | 76 Limiter Amp | compressor | sí | `Fet76.h` | mix, gain, in, out, att, rel, ratio | So: wingdyn/Classic.h (mesurat amb l'UADx 1176LN), el mateix que la secció 76 del *VINTAGE*. |
| `LA` | LA Leveler | compressor | sí | `LaLeveler.h` | mix, gain, ingain, peak, mode | So: wingdyn/Classic.h (mesurat amb l'UADx LA-2A Gray), el mateix que la secció LA del *VINTAGE*. |
| `F670` | Fair Kid | compressor | sí | `FairKid.h` | mix, gain, in, thr, time, bias | Variable-mu: colze molt ample (DC BIAS més baix, encara més), INPUT GAIN abans de la vàlvula (unitat a -10 dB), |
| `NSTR` | No-Stressor | compressor | sí | `NoStressor.h` | mix, gain, in, att, rel, out, ratio | Aproximació. Escales relatives (0-10): INPUT baixa el llindar; ATTACK de 50 µs a 30 ms; RELEASE de 50 ms a 3,5 s; |
| `2250` | PIA 2250 Rack | compressor | sí | `Pia2250.h` | mix, gain, thr, ratio, att, rel, knee, type | ATTACK FAST/MED/SLOW (depèn del senyal: aquí 1/5/20 ms); KNEE SOFT/HARD; TYPE OLD (realimentat: més suau) / NEW. |
| `L100` | LTA100 Leveler | compressor | sí | `Lta100.h` | mix, gain, gr, ingain, att, rel | Aproximació: GAIN REDUCTION (0-10) baixa el llindar i puja la relació; ATTACK i RELEASE de tres posicions |
| `CMB` | PSE/LA Combo | compressor | sí | `PseLa.h` | mix, gain, thr, depth, fast, peak, ingain, cpeak, cmode | El Source Extractor (porta) i el LA Leveler, un darrere l'altre. |
| `WAVE` | Wave Designer | altres | encara no (passa sense tocar) | `WaveDesigner.h` | mix, gain, att, sust, g | Modelador de transitoris: encara no s'emula (el so passa sense tocar). |
| `RIDE` | Auto Rider | altres | encara no (passa sense tocar) | `AutoRider.h` | mix, gain, thr, tgt, spd, ratio, hld, range | Encara no s'emula (el so passa sense tocar). |
| `WARM` | SOUL Warmth Pre | altres | encara no (passa sense tocar) | `SoulWarmth.h` | mix, gain, drv, hrm, col, trim, wmix | Pre de consola britànica (saturació): encara no s'emula al lloc de dinàmica (el so passa sense tocar). |
| `DUCK` | Ducker | porta/expansor | sí | `Ducker.h` | mix, gain, thr, range, att, hld, rel | Atenua RANGE quan el senyal passa del llindar. (Sense KEY SOURCE de moment: respon al mateix senyal.) |
| `9000G` | SOUL 9000 Gate | porta/expansor | sí | `Soul9000Gate.h` | mix, gain, thr, range, mode, hld, rel, fast | MODE: GATE = porta; EXP = expansor 2:1 (el botó 2:1). FAST: atac 0,1 ms (si no, 1,5 ms). |
| `E88` | Even 88 Gate | porta/expansor | sí | `Even88Gate.h` | mix, gain, thr, m40, hyst, range, rel, fast | -40: el llindar 40 dB més avall; FAST: atac de 50 µs (si no, 500 µs). (La histèresi encara no.) |
| `D241G` | DRAW MORE 241 | porta/expansor | sí | `DrawMoreGate.h` | mix, gain, thr, slow | Expansor suau a prop del llindar que es torna porta més avall (aquí: expansor 1:3 fins a 60 dB). SLOW: alliberament llarg. |
| `DS902` | BDX902 De-Esser | de-esser | sí | `Bdx902.h` | mix, gain, f, range, mode | Aproximació: una banda dinàmica a FREQUENCY que baixa fins a RANGE. (L'original compara els aguts amb el senyal |
| `PSE` | Source Extractor | porta/expansor | sí | `SourceExtractor.h` | mix, gain, thr, depth, fast, peak | Porta; DEPTH és l'atenuació. FAST i PEAK trien els temps (taula 11.33 del manual). També la fa servir el PSE/LA Combo. |

**Ajustats amb mesures** (fxprobe, 21-11-2026): SOUL 9000 (UADx SSL E Channel Strip: corba i atac), SOUL Bus Comp
(UADx SSL G Bus: RELEASE i AUTO), 76 Limiter Amp (UADx 1176LN; l'atac, més ràpid com més INPUT, amb la tercera tanda)
i LA Leveler (UADx LA-2A Gray, primera tanda). La resta són
aproximacions a partir del manual.
