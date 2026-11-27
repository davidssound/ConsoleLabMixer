# CLAUDE.md — Console Lab Mixer

Context per a Claude Code. El README.md és el manual per a l'usuari; aquest fitxer explica com treballem.

## Qui i com

- L'usuari és el David. Té més de 20 anys de tècnic de so i ha estat professor de so. Programa amb ajuda d'IA.
  Compila al **Mac** (Apple Silicon, JUCE **8.0.13**, Xcode: `./fer.sh` o `cmake --build build`) i obre la versió Debug
  (el nostre codi va amb -O3 també en Debug: `CLMIXER_FAST_DEBUG`).
- **Respon sempre en català.** També van en català els comentaris del codi, els textos de la interfície, els
  missatges de les proves i els README.
  - Textos amb accents a la interfície: `U ("...")` o `juce::String::fromUTF8`. Mai un literal pla dins
    `juce::String`: surt "Ã³" (i en Debug, un avís de JUCE).
- És un repositori git (branca `main`). De moment només local; GitHub (privat) més endavant. No facis commits si no
  t'ho demana.
- Quan acabis una feina: totes les proves passen, els README estan al dia (el principal i `core/mixer/README.md`) i li
  expliques el que has fet en un resum curt, en català.

## Germà: M32Emu (Console Lab)

El projecte va sortir de `../M32Emu` (Console Lab: emulació de la Midas M32 i la Behringer WING) el 23-11-2026.
- `core/` (menys `core/mixer/`) és una **còpia** del nucli de M32Emu. **No el modifiquis aquí**: els canvis als
  models de dinàmica, efectes, etc. es fan a M32Emu i es porten amb `tools/actualitza_nucli.sh` (llista a
  `tools/nucli.txt`). Si cal un canvi al nucli per al mesclador, digues-ho al David (s'ha de fer a M32Emu).
- `ui/` va venir de M32Emu (WingLook.h, Graphs.*, M32LookAndFeel.h, CpuMeter.h) però ja és d'aquí.
- `fxkit/` (24-11-2026): els efectes com a plugins (unitat, pantalla, editor), **compartit** amb M32Emu. Ara la font és
  aquí; quan M32Emu l'adopti (`fxkit/PER_A_M32EMU.md`), serà allà i es portarà com `core/` (ja és a `tools/nucli.txt`).
  Si canvies l'API (`Unit`, `Binding`, `Info`), cal canviar també M32Emu: digues-ho al David.
- Els models de dinàmica i les seves claus: `core/wingdyn/README.md`. Els circuits (LA-2A, 1176): `core/wingdyn/`.

## Mapa del codi

```
src/MixerMain.cpp      l'app: Session (model, motor, TaskPool, targeta, PluginRack), pàgines CANALS (bancs, ORDENA i
                       arrossegar), CANAL (◀ ▶: canal anterior / següent; COPIA / ENGANXA la tira: PasteStripDialog; ENTRADA, GATE, EQ,
                       DINÀMICA, ENVIAMENTS, INSERTS, fader), E/S; menús i dreceres (ordres de MixerApp);
                       --shot carpeta (captures) i --plugin-selftest (AU d'Apple)
src/PluginRack.h       plugins VST3 / AU: PluginInsert (mixer::InsertProcessor), estat a l'escena, latència, finestres;
                       createChecked (Waves: el primer s'obre malament; es torna a obrir i es comprova el nom), --check-open
src/PluginScan.h       Configuració → Cerca plugins...: al fil de missatges, un fitxer cada vegada (Waves no es deixa obrir des d'un altre fil), diu per on va; --scan-test
src/MultiCard.h/.cpp   diverses targetes a la vegada: un agregat privat de CoreAudio (Mac); Configuració -> Targetes de so
                       (CardsPanel, a MixerMain.cpp), Session::setCards; --multicard-test
src/PluginBrowser.h    "+ PLUGIN": finestra per triar plugin (cerca, fabricants, plugins, ★ Recents; latència: latui, PluginRack::latencyMs / measureLatency, "pluginLatency" a la configuració)
core/mixer/            MixerModel.h (escena JSON .clmix: canals, envios sense bucles, sortides, inserts, ordre),
                       MixerEngine.h (pla: ordre i nivells del graf, latències; processat de cada canal; pas sense
                       bloquejos al fil d'àudio), TaskPool.h (fils; actius, spin, refreshThreads), FxInsert.h (una
                       fxkit::Unit com a insert), MixerState.h, ProEq.h (l'EQ: emulació de la FabFilter Pro-Q 3,
                       mesurada, també les bandes dinàmiques (Dynamics) i l'EQ d'una tira (Eq); referències a
                       tests/proq3_refs.h i proq3_dyn_refs.h, de tools/proq3/), Shown.h (els models dels menús).
                       Vegeu core/mixer/README.md
fxkit/                 els efectes com a plugins, compartit amb M32Emu: FxUnit.h (catàleg, estat JSON, Unit, Meters),
                       circuits/ (efectes de l'esquema: Psa1Circuit.h, la PSA-1 (circuit), PSA1-C, fidel al Python del
                       David (psa1/), i el RACKAMP, el mateix circuit ajustat a l'AP SansAmp Rack (RackAmpValues.h,
                       rackamp/); els circuits de dinàmica també com a efectes; vegeu circuits/README.md), dyn/ (models dels
                       llocs GATE / COMP que fa sonar fxkit: WAVE calibrat amb el Smack Attack, SPLTD-C de l'esquema del
                       David; vegeu dyn/README.md),
                       ui/FxGraphics.h (pantalla de cada família), ui/FxEditor.h (editor i finestra, Binding). Vegeu
                       fxkit/README.md. Al mesclador: fxBinding (MixerMain.cpp), FxInsert / FxRack (core/mixer)
ui/                    WingLook.h (colors, caixes, mesuradors, fader de la WING), Graphs.h/.cpp (Knob, EqGraph: el de la
                       Pro-Q, DynGraph), M32LookAndFeel.h, CpuMeter.h (ÀUDIO, BUFFER, INTERF.)
tests/mixer_tests.cpp  les proves del nucli
resources/             icona.png (la icona de l'app, ICON_BIG del CMakeLists) i icona.py (la dibuixa, amb PIL)
```

## Proves que han de passar sempre

| Prova | Què comprova |
|---|---|
| `mixer_tests` (des de `tests/`) | Model, so, dinàmica, latència, paral·lel = sèrie bit a bit, canvis mentre sona. "TOT CORRECTE" |
| `"Console Lab Mixer" --plugin-selftest` | Plugins: AUPeakLimiter i AUDelay d'Apple (so, latència compensada, estat, treure'n un). "TOT CORRECTE" |
| `"Console Lab Mixer" --record-test` | Gravar: 1 s del main i de l'entrada d'un canal a WAV, sense targeta. "TOT CORRECTE" |
| `"Console Lab Mixer" --multicard-test` | Diverses targetes: l'agregat amb dues targetes del Mac, obert i sonant. "TOT CORRECTE" (cal tenir-ne dues) |

Captures per revisar el disseny: `"Console Lab Mixer" --shot carpeta` (es poden fer amb el mesclador obert).
Fils: després de tocar MixerEngine o TaskPool, passa també `mixer_tests` amb `-fsanitize=thread` (ha de sortir net).

## Regles del motor (no les trenquis)

- Al fil d'àudio: res de memòria nova, res d'alliberar, cap bloqueig. Els plans es fan al fil de missatges i es
  retiren allà (`collect`).
- Cada canal només escriu els seus buffers i llegeix els de les seves fonts (per això els d'un nivell van en paral·lel).
- El processat d'un canal només es reconfigura si canvia `sig` (tot menys envios, nom, color, fader, pan, mute i
  els inserts: els plugins i els efectes es configuren sols).
- Els fils de càlcul: temps real amb el període de la targeta i al workgroup (Session, `makeRealtime`). Si giren
  esperant feina més del que permet el pressupost de temps real (80 % del període), el sistema els castiga: vigila
  `setSpin`.
- L'ordre de les tires és sempre per grups (canals, busos, mains, matrius): no ho trenquis al model. L'ordre lliure
  de CANALS -> TOTS és a part (`allOrder`, només per mostrar-les).

## Estat (23-11-2026)

Fet: canals sense límit, GATE / EQ / COMP, envios en graf lliure, E/S, latència compensada, càlcul en paral·lel,
plugins VST3 / AU, aspecte de la WING (pàgines CANALS / CANAL / E/S, bancs, ordre per grups i arrossegant), escenes,
solo i monitor (PFL / AFL, exclusiu, dim, mono; els solos no són de l'escena), efectes de la WING als inserts (fxkit:
com a plugins, amb la pantalla de M32Emu i canvi de model), fils en
temps real al workgroup (actius segons l'escena), cerca de plugins pròpia, mode dels busos (PRE / POST / SUBGRUP),
SOF als busos i matrius, copiar i enganxar GATE / EQ / COMP, copiar una tira sencera i enganxar-ne els mòduls triats
(també els inserts amb els paràmetres), dreceres de teclat (⌘N / ⌘O / ⌘S / ⇧⌘S, ⇧⌘C / ⇧⌘V: ordres de l'app,
`ApplicationCommandManager`), ORDENA (a TOTS, ordre lliure: `allOrder`), colors de les tires, l'scroll de cada banc
es recorda, RTA a l'EQ (PRE / POST), desfer / refer (⌘Z / ⇧⌘Z, menú Edita: fotos de l'escena, Session::undo),
LC / HC com a punts al gràfic de l'EQ, l'EQ és una emulació de la Pro-Q 3 (fins a 24 bandes, 9 formes, pendents;
mesurada amb --render-batch), amb bandes dinàmiques com la Pro-Q 3 (RANG, LLINDAR / AUTO; detector, corba, temps i
Auto mesurats; ⌘ + arrossegar al gràfic), un plugin VST3 / AU als llocs GATE / COMP (el GATE: abans de l'EQ), els menús de models
només amb els que tenim fets (Shown.h; sense "WING" al nom), PSA-1 (circuit) a + EFECTE (fxkit/circuits: el model de Python del David,
fidel), RACKAMP com l'AP SansAmp Rack (el circuit de la PSA-1 ajustat; res del GTR), els circuits de dinàmica (LA-2A,
1176, Transient Designer) també com a efectes d'insert, Wave Designer amb so (calibrat amb el Smack Attack) i Transient Designer (circuit) als
llocs GATE / COMP (fxkit/dyn), --render (fer passar un WAV per un plugin, per mesurar), colors matisats i FORT
(colorStrong), diverses targetes a la vegada (agregat de CoreAudio: MultiCard), gravar (● GRAVA, ⌘R, Arxiu ->
Gravació...: fonts de l'escena "rec", alineades; Engine::setRecord / RecordSink, Session::Recorder; --record-test).

Pendent: DCA, enllaç de faders, escenes amb noms, que M32Emu adopti fxkit (`fxkit/PER_A_M32EMU.md`), efectes de la M32
als inserts (com a unitats de fxkit), proves amb UAD i Waves des de diversos fils (el David fa servir UADx).
