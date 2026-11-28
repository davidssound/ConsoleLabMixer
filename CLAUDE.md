# CLAUDE.md — Console Lab Mixer

El manual és README.md; el nucli, core/mixer/README.md. Aquí, només com treballem.

## Normes

- Usuari: el David, tècnic de so (20+ anys). Mac Apple Silicon, JUCE 8.0.13: `cmake --build build`; obre la Debug
  (el nostre codi va a -O3 també en Debug).
- **Tot en català**: respostes, comentaris, interfície, proves, README. Textos amb accents a la interfície: `U ("...")`
  (mai un literal pla dins `juce::String`).
- Git, branca `main`. **Cap commit si no ho demana.**
- En acabar: proves en verd, README al dia (el principal i `core/mixer/README.md`), resum curt.
- La feina pendent és a `Llista de coses a fer.txt`.
- Fes les proves justes, no cal fer un test de tot si no es estrictement necessari.

## M32Emu (`../M32Emu`, una altra sessió hi treballa: no toquis el seu codi)

- `core/` (menys `core/mixer/`) és una còpia del nucli de M32Emu: **no el modifiquis**. Es porta amb
  `tools/actualitza_nucli.sh`. Si cal un canvi, digues-ho al David.
- `fxkit/` és compartit (la font és aquí). Si canvies l'API (`Unit`, `Binding`, `Info`), digues-ho al David.

## On és cada cosa

- `src/MixerMain.cpp`: l'app (Session, pàgines, diàlegs, menús, modes de prova `--...`).
- `src/PluginRack.h`, `PluginScan.h`, `PluginBrowser.h`: plugins. `src/MultiCard.*`: diverses targetes (CoreAudio).
- `core/mixer/`: model, motor, EQ (`ProEq.h`, la Pro-Q 3), fils. `fxkit/`: efectes. `ui/`: aspecte i gràfics.
- `plugins/ltcgen/`: el plugin generador d'LTC (el so, `LtcWriter`, és a `core/mixer/Timecode.h`). Prova: `auval -v aufx Ltcg Dvsd`.
- `tests/mixer_tests.cpp`; `tools/proq3/` (mesures de la Pro-Q 3).

## Proves (han de dir "TOT CORRECTE")

- `mixer_tests` (des de `tests/`). Si toques MixerEngine o TaskPool, també amb `-fsanitize=thread` (net).
- App: `--plugin-selftest`, `--record-test`, `--multicard-test` (cal tenir dues targetes).
- Captures: `--shot carpeta`.

## Regles del motor

- Fil d'àudio: cap reserva ni alliberament de memòria, cap bloqueig. Els plans es fan i es retiren al fil de missatges.
- Cada tira escriu només els seus buffers (les d'un nivell van en paral·lel).
- Una tira només es reconfigura si canvia `sig` (tot menys envios, nom, colors, fader, pan, mute, inserts).
- Fils en temps real al workgroup: vigila `setSpin` (si giren massa, el sistema els castiga).
- L'ordre del model és sempre per grups; l'ordre lliure de TOTS és a part (`allOrder`).
