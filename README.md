# Console Lab Mixer

Un mesclador de directe per al Mac, amb la targeta de so: tantes tires com calgui, encaminament lliure, plugins VST3 /
AU als inserts i l'aspecte de la WING. Fa servir els processadors de dinàmica de Console Lab (els 32 models de la WING i
els circuits del LA-2A i el 1176).

## Què fa

- **Canals sense límit**, de quatre menes: **canal** (mono o estèreo), **bus**, **matriu** i **main**. Tots tenen el
  mateix: entrada (qualsevol entrada física), guany, fase, LO CUT / HI CUT, **GATE**, **EQ** de 4 bandes, **COMP**,
  inserts, mute, fader i pan. Als llocs GATE i COMP hi va qualsevol dels 32 models de dinàmica de la WING o els circuits
  (LA-2A i 1176). Es creen amb els botons de dalt (+ CANAL, + CANAL ST, + BUS, + MATRIU, + MAIN) o el menú Canal.
- **Envios lliures:** qualsevol canal pot enviar a qualsevol altre (un canal a un bus, un bus a un altre bus, un main a
  una matriu...), amb nivell, pan i presa (entrada, pre-fader o post-fader). No deixa fer bucles: la llista "+ Envia a..." només
  mostra on es pot enviar.
- **Busos: PRE, POST o SUBGRUP.** A la pàgina d'un bus, ENTRADA → **ENVIOS AL BUS** tria com hi arriben **tots** els
  envios: abans del fader, després, o com a **subgrup** (després del fader i del pan del canal, a 0 dB: sense nivell,
  només ON). A les cel·les dels envios cap a un bus hi surt el mode del bus. Les escenes d'abans: el mode surt dels
  envios que ja hi arribaven.
- **SOF (Sends On Fader):** a la pàgina CANALS, el selector **SOF** (al costat d'ORDENA) tria un bus, un subgrup o una
  matriu. Els faders de la pàgina passen a ser els nivells dels envios cap allà (en el seu color), i sota cada fader hi
  ha un botó amb el nom del bus: encén o apaga l'envio, o el crea si encara no n'hi ha (a -oo). En un **subgrup**, els
  faders queden bloquejats (són els dels canals) i només es fa servir el botó. El fader del bus o la matriu continua
  sent el seu. "SOF: —" torna als faders normals.
- **Els envios nous neixen a -oo** (des de "+ Envia a..." o des del SOF): els puges tu. (L'envio al main que es crea
  amb cada canal nou va a 0 dB.)
- **Copiar i enganxar GATE, EQ i COMP:** a la pàgina CANAL, les icones de dalt a la dreta de cada caixa. Copiar desa
  tota la secció (el model, l'ON i els valors) al porta-retalls del Mac (serveix entre escenes); enganxar la posa a
  aquest canal, a tots els canals, a tots els busos, a totes les tires o a una de concreta (si és a més d'una, ho
  pregunta: no es pot desfer).
- **Entrades i sortides:** cada canal tria les seves entrades físiques; la pàgina **E/S** diu què surt per cada sortida
  física: el post-fader (L o R) d'un canal, el pre-fader (sortida directa) o l'entrada.
- **Inserts** (després del COMP, abans del fader), a la pàgina CANAL: ON, ▲ (l'ordre) i × (treure'l).
  - **+ EFECTE:** els efectes de Console Lab, els 63 del rack de la WING (reverbs, delays, modulació, pitch,
    excitadors, subharmònics, amplificadors, EQ, dinàmica, channel strips), per famílies. Clic al nom: la finestra amb
    els paràmetres i el MIX (sec / processat). Sonen amb el mateix motor que l'emulació de la WING.
  - **+ PLUGIN:** plugins VST3 / AU. Clic al nom: la finestra del plugin. L'estat de cada plugin es desa a l'escena.
  - **Configuració → Cerca plugins...:** cerca en un fil a part (la finestra no es glaça) i diu per on va: el nom de
    cada plugin o fitxer, quanta estona hi porta i què hi ha trobat. Un paquet VST3 com les WaveShell de Waves en porta
    centenars i els obre tots en una sola passada: la llista surt quan acaba (en AU, cada plugin de Waves surt per
    separat). Els que es van penjar l'última vegada queden apartats; es poden tornar a provar. **Configuració → Llista
    de plugins...:** la llista de JUCE (treure'n, ordenar...).
- **Solo i monitor:** botó **SOLO** a cada tira (pàgines CANALS i CANAL). El monitor (cascos, falca de l'operador)
  escolta la suma dels solos o, si no n'hi ha cap, la seva font (el main). Els canals fan el solo en **PFL**
  (pre-fader) i els busos, mains i matrius en **AFL** (post-fader); es pot canviar a E/S → MONITOR, on també hi ha
  **EXCLUSIU** (un solo apaga els altres), **MONO**, **DIM** i el nivell. El monitor surt per les sortides on triïs
  **MONITOR L / R** (E/S → SORTIDES). A la barra de dalt: **SOLO** (encès si n'hi ha algun; clic: els treu tots), DIM,
  el nivell, el mesurador i per on surt. Els solos no es desen a l'escena; la configuració del monitor sí. El monitor
  va alineat amb el main (latència) i el solo no toca mai el main.
- **Latència compensada:** si un canal té latència (un plugin, el 1176 (circuit)), els envios i les sortides es
  retarden perquè tot arribi alineat.
- **Tots els nuclis:** els canals que no depenen l'un de l'altre es calculen alhora en diversos fils. 128 canals amb
  GATE i COMP a 96 kHz: ~12 % amb 8 fils (en un sol fil serien ~50 %). Els fils van en temps real, amb el període de
  la targeta, i units al *workgroup* d'àudio del Mac (el sistema els tracta com el fil de la targeta). Quants hi
  treballen depèn de l'escena (**Configuració → Fils de càlcul**: Automàtic, cap o un nombre fix): amb poques tires i
  buffers petits, menys fils van més regulars (amb 96 kHz / 64 mostres, el BUFFER passa de saltar entre el 30 i el
  150 % a quedar-se al voltant del 30 %).
- L'aspecte és el de la WING: pàgines **CANALS** (mini-EQ, GATE / COMP / INS amb la reducció, pan, mute, fader i
  mesuradors; clic al nom: el canal), **CANAL** (ENTRADA, GATE i DINÀMICA amb la corba, EQ amb el gràfic, ENVIAMENTS,
  INSERTS i el fader) i **E/S**. A CANALS, els bancs **TOTS**, **CANALS**, **BUSOS** i **MAINS · MATRIUS**.
- **L'ordre dels canals:** sempre per grups, **canals, busos, mains, matrius** (també a TOTS). Per canviar-lo, encén
  **ORDENA** a CANALS i arrossega el nom d'un canal dins del seu grup (una línia taronja diu on anirà). Amb ORDENA
  apagat, el nom només obre el canal (no es pot desordenar per error).
- A la pàgina CANAL, **◀ ▶** van al canal anterior o al següent.
- **Escenes** `.clmix` (JSON): Arxiu → Escena nova, Obre, Desa, Desa com a. L'escena actual es desa sola i es torna
  a obrir en engegar. Configuració → Targeta de so.
- **CPU** a la barra de dalt: ÀUDIO (de mitjana), BUFFER (el bloc més lent: al 100 % hi ha un tall), INTERF. (la
  interfície) i els talls.

## Compilar

Cal Xcode i CMake. JUCE (8.0.13) es baixa sol la primera vegada.

```
./fer.sh                                  # de zero: cmake -B build -G Xcode i compila
cmake --build build                       # les vegades següents
```

L'app: `build/ConsoleLabMixer_artefacts/Debug/Console Lab Mixer.app` (el nostre codi va optimitzat també en Debug).

## Proves

- `mixer_tests` (des de `tests/`): el model (escena, envios sense bucles, ordre), el so, la dinàmica, la latència,
  el càlcul en paral·lel (igual bit a bit que en sèrie) i els canvis mentre sona. Ha de dir TOT CORRECTE.
- `"Console Lab Mixer" --plugin-selftest`: obre plugins AU d'Apple com a inserts (so, latència, estat).
- `"Console Lab Mixer" --shot carpeta`: captures de les pàgines (no obre la targeta ni desa res).

## D'on ve el nucli

El projecte va sortir de **M32Emu** (Console Lab) el 23-11-2026 (commit `5e5fae0` de M32Emu, amb els canvis d'aquell dia).
Els processadors (`core/`, menys `core/mixer/`) són una **còpia** dels de M32Emu: els models de dinàmica
(`core/wingdyn/`), els efectes (`core/wingfx/`, `core/fxdsp/`), el processador de la WING (`core/WingEngine.h`),
l'EQ de la M32 i el JSON. Per portar-hi el que es calibri a M32Emu:

```
tools/actualitza_nucli.sh ../M32Emu       # copia els fitxers de tools/nucli.txt
```

i després compilar i passar les proves. `ui/Graphs.*`, `ui/WingLook.h`, `ui/M32LookAndFeel.h` i
`ui/CpuMeter.h` també vénen de M32Emu, però ja són del projecte (no les actualitza l'script).

## Estructura

```
src/MixerMain.cpp    l'app: sessió (escena, motor, fils, targeta), pàgines CANALS / CANAL / E/S, menús, --shot,
                     --plugin-selftest
src/PluginRack.h     els plugins VST3 / AU dels inserts (obrir, estat, latència, finestres)
src/PluginScan.h     la cerca de plugins (fil a part, dient per on va)
core/mixer/          el nucli del mesclador (vegeu core/mixer/README.md): MixerModel (escena), MixerEngine (motor),
                     TaskPool (fils), FxInsert (els efectes nostres als inserts), MixerState
core/...             el nucli copiat de M32Emu (tools/nucli.txt)
ui/                  aspecte de la WING (WingLook.h), gràfics d'EQ i de dinàmica (Graphs.*), CPU (CpuMeter.h)
tests/mixer_tests.cpp
tools/               actualitza_nucli.sh i nucli.txt
```

## Pendent

DCA, enllaç de faders, escenes amb noms (*snapshots*), RTA a l'EQ, els efectes de la M32 als inserts (ara hi ha els
de la WING), els paràmetres "especials" dels efectes (número o opció) a la finestra de l'efecte.
