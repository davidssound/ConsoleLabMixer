# Console Lab Mixer

Un mesclador de directe per al Mac, amb la targeta de so: tantes tires com calgui, encaminament lliure, plugins VST3 /
AU als inserts i l'aspecte de la WING. Fa servir els processadors de dinàmica de Console Lab (els 32 models de la WING i
els circuits del LA-2A i el 1176).

Són dues apps: el **motor** (Console Lab Mixer Motor: el so, la targeta, els plugins) i el **control** (Console Lab
Mixer: la interfície). A un motor s'hi poden connectar diversos controls alhora, des del mateix Mac o des d'altres de la
xarxa (vegeu "Motor i controls").

## Motor i controls

- **Console Lab Mixer Motor** fa el so: el xou, la targeta (o les targetes), els plugins i els efectes, el MIDI i el
  timecode, la gravació, les escenes i el desfer. Desa el xou sol (cada ~10 s si hi ha canvis) i, en tornar a engegar,
  hi torna. La seva finestra diu l'adreça: el nom de l'ordinador a la xarxa (mDNS: `Nom.local`), les IP de les connexions
  de xarxa connectades (a Windows, si n'hi ha de targetes de xarxa de debò, no les de les màquines virtuals) i el port; el xou, la targeta, la latència, la CPU, els plugins que carrega
  i els **controls connectats**, i té els botons de les seves finestres: **Targetes de so...**, **Cerca plugins...**,
  **Llista de plugins...** i **Obre el control**. Tancar la finestra només l'amaga (el so continua); per tancar el motor,
  ⌘Q o Motor → Tanca el motor... des d'un control.
- **Console Lab Mixer** és la interfície de sempre (CANALS, CANAL, E/S, escenes, menús). Quan s'obre es connecta al
  motor de l'última vegada (la primera, el d'aquest Mac) i, si és aquest Mac i no n'hi ha cap d'engegat, l'engega sol
  (sense la seva finestra i sense que passi al davant del control). Mentre no hi és, la pantalla d'espera ho diu; si la
  connexió es talla, s'hi torna a connectar sol i continua on era. Si al cap d'una estona no el troba (10 s; el d'aquest
  Mac, que pot estar engegant-se, 20 s), la mateixa pantalla deixa **triar-ne un altre**: aquest Mac, els que es veuen a
  la xarxa o una adreça (IP i port). Mentrestant continua provant el d'ara: si arriba, s'hi connecta sol. La pantalla
  diu per què no s'hi connecta: no hi ha cap motor en aquell port, l'ordinador no respon, el Mac no deixa sortir el
  control a la xarxa local (Configuració del Sistema → Privadesa i seguretat → Xarxa local), o el motor accepta la
  connexió però no contesta (penjat). Si el motor és amagat, un clic a la seva icona del
  Dock (o obrir-lo des del Finder) fa veure la seva finestra.
- **Diversos controls alhora:** tots veuen i toquen el mateix xou. El que fa un (un fader, un canal nou, cridar una
  escena) apareix als altres de seguida; si dos toquen el mateix control alhora, guanya l'últim que arriba al motor, i
  tots acaben igual. Cada control té la seva vista: la pàgina, el canal obert, les finestres a part, "Sense gràfics".
  I el seu **monitor**: els seus SOLO i el que sent als cascos (vegeu "Solo i monitor"); els altres no se n'adonen.
- **Si el control es tanca o es penja, el so no s'atura** (el motor és una altra app).
- **El menú Motor** (al control): quin motor és i on (i quants controls hi ha connectats), **Mostra la finestra del
  motor**, **Targetes de so...**, **Cerca plugins...** i **Llista de plugins...** (s'obren a la pantalla del motor), els
  **Fils de càlcul**, **Connecta't a un altre motor** (aquest Mac, els que es veuen a la xarxa, o una adreça) i **Tanca el
  motor...**. Si el motor és aquest Mac, la finestra que s'obre passa al davant del control (abans quedava darrere: des
  de macOS 14 una app no es pot posar al davant sola; el control li cedeix el lloc i el motor s'activa).
- **A la xarxa:** el motor escolta al port TCP 52710 i s'anuncia per UDP (52711), de manera que els controls de la
  mateixa xarxa el troben sols (Motor → Connecta't a un altre motor). Per una xarxa on no arribi l'anunci: "Una
  adreça..." (el nom `Nom.local` o la IP que diu la finestra del motor). El nom l'anuncia el sistema per mDNS: el Mac
  sempre (Bonjour: Configuració del Sistema → General → Compartir → Nom local); Windows 10 i 11, el servei Client DNS
  (el nom de l'equip), però no si la xarxa és **pública** (el tallafoc no deixa passar "mDNS (UDP-In)"): posa-la
  privada. Si s'ha apagat l'mDNS a Windows (EnableMDNS = 0), la finestra només diu les IP. El Mac pot demanar permís per acceptar connexions al motor.
- **Els fitxers són de l'ordinador del control:** Obre, Desa, les plantilles i els recents fan servir el disc d'aquell
  Mac; el xou viatja al motor. Si el xou d'ara es va desar en un altre ordinador, Desa demana on (no trepitja res).
- **Les finestres dels plugins** (VST3 / AU) **s'obren al Mac del motor** (és on sonen): clic al nom d'un insert, des de
  qualsevol control. Si el control és el mateix Mac, la finestra passa al davant. **Si el control és un altre ordinador,
  la finestra del plugin s'hi veu compartida per la xarxa:** el motor obre la de debò a la seva pantalla (per sobre de
  tot, mentre es comparteix) i el control en mostra una còpia en una finestra seva, amb el ratolí (clic, arrossegar,
  doble clic, botó dret, roda) i el teclat, que tornen al motor com si fossin de debò. Els desplegables i els menús del
  plugin surten al control al mateix lloc. Tancar-la al control la tanca al motor (si s'havia obert per això), i tancar
  la del motor la tanca al control; si el plugin es pot fer més gran, la del control també. Va a unes 30 imatges per
  segon i només s'envia el que canvia (a trossos, en JPEG): un plugin quiet no gasta xarxa. Mentre algú la fa servir, el
  cursor de la pantalla del motor es mou on és el ratolí del control (com un escriptori remot). No cal cap permís al Mac
  del motor (les finestres que es capturen són seves). Els menús natius de macOS que obre algun plugin (no els de JUCE)
  surten a la pantalla del motor, no al control. Les dels efectes nostres s'obren al control, però sense els mesuradors
  IN / OUT ni el SOLO del C5-Combinator (són al motor).
- L'RTA de l'EQ: n'hi ha un al motor; si dos controls el miren alhora, mana l'últim que ha canviat de canal.

## Què fa

- **Canals sense límit**, de quatre menes: **canal** (mono o estèreo), **bus**, **matriu** i **main**. Tots tenen el
  mateix: entrada (qualsevol entrada física), guany, fase, LO CUT / HI CUT, **GATE**, **EQ** (la FabFilter Pro-Q 3:
  vegeu més avall), **COMP**, inserts, mute, fader i pan. Als llocs GATE i COMP hi va un model de dinàmica, un circuit
  (LA-2A, 1176 i Transient Designer) o un **plugin** (VST3 / AU).
- **Els menús de models**, només amb els que ja tenim fets: al GATE, Gate/Expander, Expander i Source Extractor; a
  la DINÀMICA, Compressor; a tots dos, els circuits i el Wave Designer; a + EFECTE, les reverbs, els circuits i el
  RACKAMP. Els noms van sense "WING" al davant. Els altres models de la WING hi continuen sent: un xou que en té un
  sona igual i el desplegable l'ensenya a "Del xou" (`core/mixer/Shown.h`).
- **Plugins mono i estèreo en tires mono i estèreo:** un plugin mono en una tira estèreo rep (L + R) / 2 i surt pels
  dos costats; un d'estèreo en una tira mono rep el mateix pels dos canals i se'n fa la mitjana. (Abans, un plugin
  mono en una tira mono sonava 6 dB més fluix en VST3, i en AU, meitat processat i meitat sec.)
- **Un plugin al GATE o a la DINÀMICA:** al desplegable del model, "Plugin (VST3 / AU)..." obre la finestra de plugins
  i el posa en aquell lloc, en lloc del model de dinàmica. Al GATE sona **abans de l'EQ** (per als plugins que hi
  interessa: un de-esser, un gate extern, un preamp...); a la DINÀMICA, on hi ha el compressor. Clic al nom: la seva
  finestra. El botó GATE / COMP l'encén i l'apaga (amb fos); la latència es compensa, i l'estat es desa al xou
  (i es copia i s'enganxa amb la secció o la tira, com un plugin nou). El **Wave Designer** (modelador de transitoris: ATTACK, SUSTAIN) sona com el Waves
  Smack Attack, amb què s'ha calibrat; el **Transient Designer (circuit)** és l'SPL Transient Designer fet a partir de
  l'esquema, amb els mateixos controls (vegeu `fxkit/dyn/README.md`). Es creen amb el menú Canal: d'un en un (Afegeix un canal mono...;
  els busos, directament **bus PRE**, **bus POST** o **subgrup**)
  o molts alhora amb **Crea una llista de canals...**: files de què i quants (8 canals mono, 2 estèreo, 4 mono més, 4
  busos PRE, 2 subgrups...), en l'ordre que es crearan (▲ ▼), amb els noms que tindran. Cada una va al final del seu grup (el model va per
  grups: un bus entremig no queda entre canals); dins del grup, en l'ordre de la llista. Recorda l'última llista.
- **Envios lliures:** qualsevol canal pot enviar a qualsevol altre (un canal a un bus, un bus a un altre bus, un main a
  una matriu...), amb nivell, pan i presa (entrada, pre-fader o post-fader). No deixa fer bucles: la llista "+ Envia a..." només
  mostra on es pot enviar.
- **Busos: PRE, POST o SUBGRUP.** A la pàgina d'un bus, ENTRADA → **ENVIOS AL BUS** tria com hi arriben **tots** els
  envios: abans del fader, després, o com a **subgrup** (després del fader i del pan del canal, a 0 dB: sense nivell,
  només ON). Es tria ja en crear-lo (menú Canal: Afegeix un bus PRE, un bus POST o un subgrup; a la llista de canals,
  Busos PRE, Busos POST o Subgrups) i es pot canviar quan vulguis. A les cel·les dels envios cap a un bus hi surt el mode del bus. Els xous d'abans: el mode surt dels
  envios que ja hi arribaven.
- **SOF (Sends On Fader):** a la pàgina CANALS, el botó **SOF** (al costat d'ORDENA) i el desplegable del bus, subgrup
  o matriu. Amb SOF encès, els faders de la pàgina són els nivells dels envios cap allà (en el seu color), i sota cada
  fader hi ha un botó amb el nom del bus: encén o apaga l'envio, o el crea si encara no n'hi ha (a -oo). En un
  **subgrup**, els faders queden bloquejats (són els dels canals) i només es fa servir el botó. El fader del bus o la
  matriu continua sent el seu. Canviar el desplegable amb el SOF encès hi salta; tornar a prémer SOF, faders normals.
  Amb **SOF › CUE** (E/S → EL TEU MONITOR) encès, el SOF fa SOLO al bus o la matriu: sents el que hi envies. En acabar
  el SOF (o canviar de bus), el SOLO es treu; si ja l'hi tenies abans, es queda.
- **Els envios nous neixen a -oo** (des de "+ Envia a..." o des del SOF): els puges tu. (L'envio al main que es crea
  amb cada canal nou va a 0 dB.)
- **DELAY** a totes les tires (canals, busos, matrius, mains): a la pàgina CANAL, la caixa DELAY (entre INSERTS i el
  fader). Va després dels inserts i abans del pre-fader: es retarden els envios PRE i POST i les sortides; la presa
  d'entrada (IN), no. De 0 a 500 ms; al costat, els metres (343 m/s) i les mostres. S'hi pot escriure en ms o en metres
  ("3.4 m"); doble clic: 0. La compensació de latència no el compta (és el retard que es vol, per alinear micros o
  altaveus). Encendre'l, apagar-lo o canviar-lo mentre sona fa un fos de 20 ms, sense clics. Les escenes el criden amb la
  seva columna (DELAY) i COPIA / ENGANXA... també el porta.
- **GANGS** (com a la Soundcraft Vi o a l'Allen & Heath): tires que es mouen juntes. Canal → **Gangs...**, o el botó
  **GANG** a la pàgina CANAL (entrar en un gang, sortir-ne, fer-ne un de nou amb la tira). Cada gang té un nom, un color,
  un **ON** (apagat, cada tira va sola) i **què lliga**, per mòduls: ENTRADA, GATE, EQ, DINÀMICA, INSERTS, DELAY,
  ENVIAMENTS, FADER, PAN, MUTE (un gang només de FADER i MUTE, un altre de tot...). Quan toques una tira del gang, les
  altres fan el mateix moviment **en relatiu**: el fader i el nivell dels envios, en recorregut de fader (es mantenen
  les diferències; una que és a -oo puja des de baix); les freqüències i la Q, en proporció; els dB, el pan, els ms i
  els %, sumant la diferència. Sempre dins del rang de cada valor: el que arriba al límit s'hi queda (i aquella
  diferència es perd, com en una taula). Els botons (ON, MUTE...) i les opcions queden iguals a totes. Només on l'altra
  tira en té un d'igual: la mateixa banda de l'EQ, l'envio al mateix bus, el mateix model de GATE / COMP (canviar el
  model el canvia a totes), el mateix efecte o plugin a la mateixa posició d'insert. Una tira només pot ser d'un gang;
  a CANALS duu una etiqueta amb el color i el nom del gang. Els gangs es desen amb el xou i les escenes no els toquen.
- **AUTOAJUST** (pàgina CANAL, a la capçalera d'ENTRADA, GATE, EQ i DINÀMICA): el motor escolta aquell canal de nou (feu-lo
  sonar com sonarà) i, quan n'ha sentit 6 s de so, ajusta el mòdul ell mateix (es pot desfer). Mentre escolta, el botó
  és vermell i compta els segons; tornar-lo a prémer el cancel·la. **ENTRADA:** el TRIM porta els pics dels moments
  forts al NIVELL (el de Processa els canals; per defecte -12 dBFS de pic). **GATE:** el GATE de la WING, amb el
  llindar entre la sang (el que sent el micro quan el seu instrument calla) i els cops; porta per al bombo, la caixa i
  els toms, expansor (1:2 o 1:3, RANGE de 6 a 20 dB) per a la resta. **EQ:** l'EQ de partida (talls on sobra i realços
  suaus). **DINÀMICA:** el compressor segons l'instrument i el seu GAIN perquè en surtin els pics com hi entren (amb el
  LO CUT i l'EQ que el canal té en aquell moment). L'instrument, el que reconeix el classificador; si no el reconeix,
  receptes genèriques. Si se'n premen diversos, primer el TRIM i, amb el TRIM nou, la resta (6 s més). Amb el ratolí
  a sobre, el que ha fet l'últim autoajust del canal. **No hi va de cop:** cada paràmetre es mou fins al seu valor,
  d'un en un (0,35 s cadascun; el TRIM, 0,7 s), i es veu i se sent com s'hi posa: el botó diu **AJUSTANT** (ambre) i
  el potenciòmetre que es mou s'encén (marc i títol). L'ordre: el TRIM; el GATE (el model, la ràtio i ON de cop;
  després THR, RANGE, ATTACK, HOLD i RELEASE); l'EQ (les bandes d'ara baixen a 0 dB i se'n van; les noves entren
  planes i van cap al seu guany, d'una en una, i se'n tria la banda); el COMP (THR, RATIO, KNEE, ATTACK, RELEASE i,
  l'últim, el GAIN). Mentre es mou, tornar-lo a prémer l'acaba ja; si toqueu el paràmetre que s'està movent, mana el
  vostre. Tot plegat és un sol pas de desfer.
  **AUTOAJUST DEL CANAL** (a baix de la caixa ENTRADA): **tot el canal, per etapes i per ordre**. Primer el TRIM (6 s
  escoltant: el botó diu ● TRIM i els segons); amb el TRIM nou torna a escoltar (● GATE · EQ · COMP) i posa, un darrere
  l'altre, el GATE, el **LO CUT** (el de l'instrument i l'estil; si no se sap què és, el que hi ha), l'EQ de partida
  (calculada amb aquest LO CUT) i el COMP amb el seu GAIN. Mentre s'hi posa, AJUSTANT EL CANAL; tornar-lo a prémer
  abans el cancel·la (mentre s'hi posa, l'acaba ja). Els botons de cada mòdul s'hi encenen a mesura que hi passa.
- **Copiar i enganxar GATE, EQ i COMP:** a la pàgina CANAL, les icones de dalt a la dreta de cada caixa. Copiar desa
  tota la secció (el model, l'ON i els valors) al porta-retalls del Mac (serveix entre xous); enganxar la posa a
  aquest canal, a tots els canals, a tots els busos, a totes les tires o a una de concreta (si és a més d'una, ho
  pregunta: no es pot desfer).
- **Copiar i enganxar una tira sencera:** a la pàgina CANAL, **COPIA** i **ENGANXA...** (a dalt, al costat d'ESBORRA),
  o Canal → Copia la tira oberta (⇧⌘C) i Enganxa la tira copiada... (⇧⌘V). Copiar ho desa tot al porta-retalls del
  Mac (serveix entre xous), també l'estat de cada plugin. Enganxar obre una finestra on tries **què** hi enganxes
  (un mòdul, uns quants o TOT: ENTRADA, GATE, EQ, DINÀMICA, INSERTS, DELAY, ENVIAMENTS, FADER, PAN, MUTE, NOM I COLOR; recorda l'última
  tria) i **a on** (la tira oberta, tots els canals, tots els busos, totes les tires o una de concreta).
  - ENTRADA: trim, fase i filtres LC / HC. L'entrada física i mono / estèreo de cada tira no canvien.
  - INSERTS: els plugins i els efectes amb tots els seus paràmetres; substitueixen els que hi hagi (cada un és un plugin
    nou, obert amb el mateix estat).
  - ENVIAMENTS: substitueixen els que hi hagi; els que farien un bucle (un bus que s'enviaria a si mateix) no s'enganxen.
  - A un grup, la tira d'on s'ha copiat no es toca. No es pot desfer.
  - Les icones de GATE, EQ i COMP també enganxen aquella secció d'una tira copiada sencera.
- **L'EQ és una emulació de la FabFilter Pro-Q 3** (mode Zero Latency, fase mínima: sense latència). Fins a 24
  bandes, com a la Pro-Q: comença buida. Al gràfic:
  - **doble clic** al buit: una banda nova (Bell) allà; a una banda: l'apaga o l'encén;
  - **arrossegar** un punt: la freqüència i el guany (els talls, el Notch i el Band Pass, només la freqüència);
  - la **roda** sobre un punt: la Q;
  - **⌘ + arrossegar** un punt amunt o avall: el rang dinàmic (vegeu més avall);
  - **clic dret** a un punt: la forma (Bell, Low Shelf, Low Cut, High Shelf, High Cut, Notch, Band Pass, Tilt Shelf,
    Flat Tilt), el pendent (de 6 a 96 dB/oct, i Brickwall als talls), fer-la dinàmica, apagar-la o esborrar-la;
    **Alt + clic**: l'esborra;
  - **clic dret** al buit: l'escala del gràfic (±3, ±6, ±12, ±30 dB).

  Sota el gràfic, un botó per banda (del color de la banda; la tria) i **+**, i els controls de la triada: ON, FORMA,
  PENDENT, FREQ (10 Hz - 30 kHz), GUANY (±30 dB), Q (0,025 - 40), DIN, RANG, AUTO, LLINDAR i ×. Com a la Pro-Q, només
  hi ha els que la forma fa servir. La banda triada surt plena al gràfic.

  **Bandes dinàmiques** (com a la Pro-Q 3): les que tenen guany (Bell, Low / High Shelf, Tilt Shelf, Flat Tilt) poden
  moure's amb el nivell. Per defecte, la dinàmica és apagada: **DIN** l'encén (si no hi havia rang, a -6 dB) i llavors
  surten RANG, AUTO i LLINDAR; també ⌘ + arrossegar el punt, o clic dret, "Fes-la dinàmica". **RANG** (±30 dB; 0: estàtica) és fins on va el guany: negatiu, la banda baixa quan el
  senyal de la banda passa del llindar (un de-esser, domar una ressonància); positiu, puja. **LLINDAR** (-90 - 0 dBFS),
  o **AUTO** (el de la Pro-Q, per defecte): el rang sencer s'aplica als pics més forts d'ara, que es van oblidant a
  1,8 dB/s (mai per sota de -40 dBFS). Tornar a apagar DIN no perd el rang. Al gràfic, la zona entre el guany i el
  guany + rang (ratlla de punts), una barra des del punt fins al rang i una ratlla blanca on és el guany ara; la corba
  es mou mentre sona. Cada banda escolta la seva part de l'entrada de l'EQ (els dos canals, lligats); no hi ha
  sidechain extern.

  **Com es mou:** també s'ha mesurat a la Pro-Q (unes 400 configuracions: escales de nivell, dos tons, ràfegues, el
  llindar Auto) i hi és tot: la corba (la sortida es queda al llindar fins al rang, amb una rodilla suau que depèn del
  rang i de l'amplada de la banda), el detector (un filtre de la banda: passa-banda, passa-baix o passa-alt), l'atac (de
  0,3 a 11 ms segons la freqüència i la Q) i l'alliberament en dues etapes (després d'una reducció llarga, en S; després
  d'una de curta, més de pressa). Amb la Pro-Q: la corba, 0,08 dB; el temps, 0,07 dB rms (vegeu `core/mixer/README.md`).

  **Com sona:** s'ha mesurat la Pro-Q 3 de veritat (unes 1.500 configuracions, amb `--render-batch`) i se n'ha tret
  la forma analògica de cada banda i com la passa a digital (vegeu `core/mixer/README.md`). Les campanes són iguals
  (0,002 dB); la resta, fins a fs/10, a menys de 0,6 dB; a prop de Nyquist (a 48 kHz, bandes de més de ~8 kHz amb Q
  baixa) s'hi aparta més, fins a uns quants dB en els casos extrems. Els xous d'abans (l'EQ de 4 bandes de la WING)
  es converteixen soles en obrir-les, amb el mateix so; les bandes planes (0 dB) no hi passen.

  Al gràfic hi ha línies cada 10 Hz fins a 100, cada 100 fins a 1k i cada 1k fins a 20k (amb el número a 100, 1k i
  10k). **LC** i **HC** (els filtres de la caixa ENTRADA) també hi surten com a punts: arrossegar-los canvia la
  freqüència (i, si eren apagats, els encén); doble clic els encén o els apaga. Apagats, només en surt la vora.
- **RTA a l'EQ:** l'espectre del canal obert, darrere la corba de l'EQ (100 bandes de 20 Hz a 20 kHz, de -90 a
  0 dBFS, i cau a poc a poc com un mesurador). **RTA** l'encén o l'apaga; **POST EQ / PRE EQ** diu on mira: després de
  l'EQ (el que surt, abans de la DINÀMICA) o abans (després del GATE). Tots dos es recorden a la configuració de l'app.
  Només s'analitza el canal obert i només mentre es veu la pàgina CANAL (si no, no costa res).
- **Entrades i sortides:** cada canal tria les seves entrades físiques; la pàgina **E/S** diu què surt per cada sortida
  física: el post-fader (L o R) d'un canal, el pre-fader (sortida directa) o l'entrada.
- **Inserts** (després del COMP, abans del fader), a la pàgina CANAL: ON, ▲ (l'ordre) i × (treure'l).
  - **+ EFECTE:** els efectes de Console Lab, per famílies: les reverbs de la WING, el RACKAMP i els circuits (els
    altres 63 models del rack de la WING hi són, però no surten al menú fins que els fem bé). Clic al nom: la finestra de
    l'efecte, la mateixa que la pàgina d'efectes de Console Lab: la pantalla (la cua de la reverb, les repeticions del
    delay, el LFO, la corba d'EQ, la dinàmica, l'amplificador...) amb els mesuradors IN / OUT, què el fa sonar, tots
    els controls, el MIX (sec / processat), l'ON i un desplegable per **canviar de model** (posa els valors per defecte
    del nou). El GEQ hi té els 31 faders; el C5-Combinator, les 5 bandes amb el SOLO (per escoltar: no es desa).
    Sonen amb el mateix motor que l'emulació de la WING (`fxkit/`, compartit amb Console Lab).
    El **RACKAMP** sona com la SansAmp PSA-1 de Tech 21 (el plugin AP SansAmp Rack, amb què s'ha ajustat). Després, a
    AMP, hi ha la **PSA-1 (circuit)**: el mateix circuit, amb els valors de l'esquema tal com són i els mateixos
    controls (sense CABINET). Tots dos tenen 0,65 ms de latència a 48 kHz (es compensa) i gasten més CPU que els altres
    (~11 % d'un nucli en estèreo). A DINÀMICA, al final, hi ha els **circuits** dels llocs GATE / COMP (LA-2A, 1176 i
    Transient Designer), per posar-los en un insert. Vegeu `fxkit/circuits/README.md`.
  - **+ PLUGIN:** plugins VST3 / AU. S'obre una finestra amb la **cerca** a dalt (escriu-hi part del nom, del
    fabricant o de la categoria: "pro q", "waves reverb"...), els **fabricants** a l'esquerra (Tots, ★ Recents i cada
    fabricant, amb quants n'hi ha) i els **plugins** a la dreta (fabricant, categoria i format). Doble clic, Retorn o
    Afegeix: el posa al canal. Amb el teclat: escriu, ↑ ↓ i Retorn; Esc tanca. Si tens VST3 i AU, es pot triar el
    format. Recorda el fabricant, el format i els últims plugins fets servir. Clic al nom d'un insert: la finestra del
    plugin. L'estat de cada plugin es desa al xou.
  - **La finestra del plugin** porta una barra a dalt: **ON / OFF** (el mateix ON de l'insert, o el del GATE / COMP si
    el plugin és en aquell lloc; apagar-lo fon cap al sec, sense clic), **MIX** (sec / processat, 0–100 %; doble clic:
    100 %) i on és (el canal, l'insert o el lloc, i la latència). El sec del MIX va retardat la latència del plugin,
    perquè arribi alineat amb el processat (sense filtre de pinta). El MIX es desa al xou (`"mix"`), el criden les
    escenes i es copia amb l'insert.
  - **Waves:** el primer plugin de Waves que s'obre (amb la WaveShell encara sense carregar) sovint surt un altre (en
    demanar el CLA-2A, el Berzerk Distortion...). El mesclador comprova el nom del que s'ha obert i, si no és el bo,
    el torna a obrir (amb el primer encara obert, el segon ja és el bo); si no, prova el mateix plugin en l'altre
    format (VST3 / AU) i el xou passa a dir aquest. Si tot i així no és el bo, el nom de l'insert ho diu en vermell
    ("⚠ un altre") i el rètol (passant-hi el ratolí) diu quin s'ha obert. És el mateix que fa el FxProbe de M32Emu.
  - **Latència (per al directe):** al cercador, la columna LATÈNCIA (en ms, a la freqüència de la targeta) i a cada
    fila d'insert del canal; a dalt de la caixa INSERTS, la **latència del canal** (GATE / COMP i inserts encesos). Si
    passa de 10 ms, en vermell. La d'un plugin només se sap quan s'ha obert alguna vegada: es recorda cada cop que
    se'n posa un. **Mesura la latència (N)** (al cercador) obre un per un els N de la llista que encara no se saben
    (filtra abans per fabricant o amb la cerca: cada un triga una mica) i la recorda.
  - **Motor → Cerca plugins...** (a la pantalla del motor)**:** diu per on va: el nom de cada plugin o fitxer abans d'obrir-lo, i després
    què hi ha trobat i quant ha trigat. Obre un fitxer cada vegada al fil principal, com el FxProbe: els de Waves (les
    WaveShell en VST3) creen una finestra mentre s'obren i, des d'un altre fil, es pengen o peten. Entre fitxer i fitxer
    la finestra respon (Atura); mentre n'obre un de gros, es queda quieta una estona (el so continua). Una WaveShell en
    porta centenars i els diu tots quan acaba (en AU, cada plugin de Waves surt per separat). Els que es van penjar
    l'última vegada queden apartats; es poden tornar a provar. **Motor → Llista
    de plugins...:** la llista de JUCE (treure'n, ordenar...).
- **Solo i monitor (cada control, el seu):** botó **SOLO** a cada tira (pàgines CANALS i CANAL). Cada control té el
  seu monitor (els cascos de l'operador): escolta la suma dels **seus** solos o, si no en té cap, la seva font (el primer
  main). Un SOLO només el sent qui l'ha premut: els altres controls no el veuen ni el senten, i el main no es mou. Els
  canals fan el solo en **PFL** (pre-fader) i els busos, mains i matrius en **AFL** (post-fader); es pot canviar a E/S →
  EL TEU MONITOR, on també hi ha **EXCLUSIU** (un solo apaga els altres), **SOF › CUE** (el SOF fa SOLO al seu bus: vegeu
  SOF), **MONO**, **DIM** i el nivell. Tot això és de
  cada control: no es desa al xou ni el criden les escenes (els valors es guarden a la configuració de cada ordinador;
  una tira concreta com a font sense solo, només per a aquell xou).
  - **On se sent: a l'ordinador del control.** El motor fa un monitor per a cada control i li envia el so per la xarxa
    (24 bits, per UDP, un paquet cada 128 mostres). A E/S → EL TEU MONITOR → **SORTIDA**, la targeta d'aquest ordinador i els canals
    (els cascos, on sigui l'operador). Sense targeta triada no surt enlloc (ni s'envia res). La targeta s'obre a la
    freqüència que ja té (si és la mateixa del motor en aquest Mac, no la toca) i el control remostreja des de la del
    motor i segueix la diferència entre els dos rellotges.
  - **Per sortides del motor:** a la llista també hi ha **SORTIDES DEL MOTOR**, des de qualsevol control (al mateix
    ordinador que el motor o en un altre). El motor treu el monitor directe per dues sortides seves (OUT 1-2, 3-4...):
    sense xarxa, sense coixí ni remostrejar, amb el retard dels mains. Serveix, per exemple, per a uns cascos sense fils
    professionals connectats al motor com a cue, o per sentir-lo per la targeta del motor des del mateix ordinador (a
    Windows, amb ASIO, el control no la pot obrir; al mateix ordinador, la targeta del motor ja no surt a la llista com a
    targeta d'aquí). A la llista de sortides, **"en ús"**: ja hi surt alguna cosa del xou, i el monitor la trepitja
    mentre el tinguis triat; **un nom**: ja hi surt el monitor d'aquell control (la caixa ho diu en vermell si les
    tries). Les sortides es recorden amb el nom del motor: connectat a un altre motor, no surt enlloc fins que les hi
    tornis a triar (allà poden ser el PA).
  - **Paquets perduts:** no es tornen a demanar. El forat s'omple amb el so d'abans (al revés, i apagant-se si el forat
    és llarg) i el paquet següent hi entra amb una fosa: no se sent cap clic, com a molt un petit "borrós". Un paquet
    que arriba tard o repetit es llença. Si l'UDP no arriba (un tallafocs, o el permís de **Xarxa local** del Mac al
    motor), al cap de 2 s el control el demana per la connexió TCP, fins que es torni a connectar.
  - **El retard:** el de la xarxa més un coixí que s'adapta sol: comença a 20 ms; si la xarxa s'encalla més del que hi
    cap, un tall i el coixí creix; quan va bé, es torna a fer petit sense fer cap tall (en una xarxa amb cable, uns
    10 ms en total; amb WiFi, més). La targeta del control s'obre amb un buffer de 128. La caixa diu el retard d'ara,
    per on arriba (UDP o TCP), els talls, les pèrdues i la freqüència del motor.
  - A la barra de dalt: **SOLO** (encès si n'hi ha algun dels teus; clic: els treu tots), DIM, el nivell, el mesurador
    del teu monitor i per on surt (deixant-hi el ratolí, com va). El monitor va alineat amb el main (latència) i el solo
    no toca mai el main. Abans el monitor era del xou i sortia per la targeta del motor (MONITOR L / R): els xous d'abans
    en perden aquesta part en obrir-los.
- **Latència compensada:** si un canal té latència (un plugin, el 1176 (circuit)), els envios i les sortides es
  retarden perquè tot arribi alineat. **Sense talls** quan la latència canvia (posar, apagar o treure un plugin):
  els retards passen del vell al nou amb un fos encreuat de 20 ms. Un plugin nou deixa passar el sec mentre s'omple i
  després fon cap al processat. La × primer l'apaga (fos) i el treu al cap d'un moment. Abans de fer sonar un plugin,
  se l'escalfa amb uns blocs de silenci (el primer bloc sovint és lent).
- **Tots els nuclis:** els canals que no depenen l'un de l'altre es calculen alhora en diversos fils. 128 canals amb
  GATE i COMP a 96 kHz: ~12 % amb 8 fils (en un sol fil serien ~50 %). Els fils van en temps real, amb el període de
  la targeta, i units al *workgroup* d'àudio del Mac (el sistema els tracta com el fil de la targeta). Quants hi
  treballen ho diu **Motor → Fils de càlcul**: Automàtic, cap o un nombre fix (s'aplica a l'acte, sense
  reiniciar). En **Automàtic** es mesura el que costa de debò cada tira (un plugin pesat compta més que un de
  lleuger) i es posa el mínim de fils que dona gairebé el millor temps: puja de seguida si cal i baixa quan fa ~2 s que
  en sobren. Amb poques tires i buffers petits, menys fils van més regulars (amb 96 kHz / 64 mostres, el BUFFER passa
  de saltar entre el 30 i el 150 % a quedar-se al voltant del 30 %).
- L'aspecte és el de la WING: pàgines **CANALS** (mini-EQ, GATE / COMP / INS amb la reducció, pan, mute, fader i
  mesuradors; clic al nom: el canal), **CANAL** (ENTRADA, GATE i DINÀMICA amb la corba, EQ amb el gràfic, ENVIAMENTS,
  INSERTS, DELAY i el fader) i **E/S**. La barra de reducció del GATE ensenya la reducció d'ara (segueix l'atac, el hold i
  l'alliberament de la porta); la del COMP, el pic i cau a poc a poc. A CANALS, els bancs **TOTS**, **CANALS**, **BUSOS** i **MAINS · MATRIUS**. Cada banc recorda on el tenies
  (l'scroll de costat), també quan tornes de CANAL o d'E/S i en tornar a obrir l'app.
- **Els mesuradors del fader** (CANALS i CANAL) fan el llarg del fader del -∞ al 0 dB, amb la seva escala: un senyal a
  -10 dBFS arriba a la marca de -10, i a 0 dBFS, a la de 0 (fan servir la mateixa corba que el fader, la de la WING).
  A sobre, a l'altura del 0, el pilot de saturació: vermell quan passa de 0 dBFS.
- **Finestres a part:** cada pàgina (CANALS, CANAL, E/S) pot anar en una finestra seva, per tenir-les en pantalles
  diferents: clic dret a la pestanya (o **Visualització**) → "En una finestra a part". La pestanya duu un símbol de
  finestra i, en clicar-la, la porta al davant. Si CANAL és a part, el clic al nom d'un canal a CANALS el mostra en aquella
  finestra (sense treure-li el teclat a CANALS). Tancar la finestra la torna a la principal. Les que són a part, i on són
  (també en una altra pantalla), es recorden en tornar a obrir l'app. Les dreceres de teclat hi funcionen igual.
- **Sense gràfics** (Visualització → Sense gràfics (controls més grans)): la pàgina CANAL sense els gràfics del GATE i
  de la DINÀMICA (ni la barra de reducció de guany) ni el de l'EQ (ni l'RTA). Els controls ocupen tota la caixa, amb els
  potenciòmetres més grans (i el títol i el valor); a l'EQ, els botons de les bandes grans, a sota els botons i
  desplegables de la banda triada i, a sota de tot, els seus potenciòmetres. És de l'app (no del xou): es recorda en
  tornar-la a obrir.
- **La finestra principal** s'obre ocupant tota la pantalla principal (la part útil: sense la barra de menús ni el
  Dock), però no en pantalla completa del Mac; es pot fer més petita com sempre.
- **Pantalles petites:** si una finestra és més petita del que necessita (la principal i CANAL, 1200 x 720 i 1200 x 650),
  el contingut s'encongeix perquè hi càpiga tot: una pantalla de 1024 x 768 a pantalla completa ho mostra sencer, al 85 %.
- **L'ordre dels canals:** encén **ORDENA** a CANALS i arrossega el nom d'un canal (una línia taronja diu on anirà).
  Amb ORDENA apagat, el nom només obre el canal (no es pot desordenar per error).
  - A **TOTS**, l'ordre és lliure: pots barrejar canals, busos, mains i matrius com vulguis. Es desa amb el xou. Un
    canal nou va després de l'últim canal. **PER GRUPS** (al costat d'ORDENA) hi torna a posar l'ordre per grups.
  - A **CANALS**, **BUSOS** i **MAINS · MATRIUS**, cada tira es mou dins del seu grup. Aquest ordre (canals, busos,
    mains, matrius) és el de TOTS mentre no n'hi hagis fet un de lliure.
- **Colors:** clic dret al nom d'una tira a CANALS, o **COLOR** a la pàgina CANAL. Hi ha 12 colors, cada un també
  **matisat** (més suau: vermell i vermell matisat...), i "Sense color". La tira queda tenyida, translúcida (a CANALS,
  tota la tira; a CANAL, la franja del nom i la caixa del fader). **FORT** (al costat de COLOR, o al menú del color)
  fa que el mateix color es vegi més. Es desa amb el xou, i "NOM I COLOR" l'enganxa a una altra tira (també FORT).
- A la pàgina CANAL, **◀ ▶** van al canal anterior o al següent, en l'ordre de TOTS.
- **Reconeix les entrades** (Canal → Reconeix les entrades..., per a la prova de so): **● ESCOLTA** i el motor escolta
  l'entrada de tots els canals mentre sonen (un per un o tota la banda). Un classificador de sons diu què hi entra (el
  d'Apple, el que fa anar el Neural Engine: macOS 12 o més; a Windows encara no n'hi ha) i, per a cada canal, la
  finestra proposa un **nom** curt (BOMBO, CAIXA, CHARLES, TOM, OH, BAIX, GTR ELÈC, GTR ACÚS, PIANO, VEU, COR, SAXO...;
  numerats si se'n repeteixen: TOM 1, TOM 2) i el **color** de la família (bateria vermell, percussió rosa, baix marró,
  guitarres taronja, teclats verd, veus cel, vents groc, cordes lila, públic gris). El NOM és un **desplegable per
  famílies** (Veus > Veu principal, Veus de cor, Veu parlada; Bateria > Bombo, Caixa, Tom, Charles, Aeris; Percussió,
  Baixos, Guitarres, Teclats, Vents, Cordes, Ambient). **Dues veus cantades:** la **veu principal** (VEU) i les **veus de
  cor** (COR 1, COR 2...; també un cor), perquè la principal ha de quedar per sobre de les altres: a la MESCLA AUTO, els
  cors van 6 dB per sota (segons el perfil), amb un LO CUT més amunt i sense la presència de la principal, i la principal
  no es deixa tapar (els cors compten com a banda). El classificador només sap que canten: si canten diversos micros,
  la principal és la que ha cantat més i les altres, de cor; si n'hi ha una de principal triada o pel nom (VEU, VOX,
  LEAD), totes les altres que canten són de cor. Pel nom també: COR, CORS, COROS, BV, BACKING. Si no l'encerta (un duet;
  a la prova de so, un per un), o el canal encara no sona, s'hi tria l'instrument al desplegable (a QUÈ SENT surt
  «triat»), i el nom i el color el segueixen. L'instrument triat el sap el motor: val també per a Processa els canals (el seu desplegable
  INSTRUMENT és el mateix) i per als AUTO de la pàgina CANAL, fins que es canvia (**Com ho sent** el torna al
  classificador) o s'obre un altre xou. **Escriu el nom...** hi posa un nom vostre (CAIXA DALT). **APLICA** posa als
  canals marcats el NOM i el COLOR. **Un canal que ja té nom d'instrument** (BOMBO, CAIXA, COR 2, GTR ACÚS..., posat
  aquí o a mà) **ja no canvia d'instrument**: Processa els canals, els AUTO i la MESCLA AUTO fan servir el que diu el nom,
  encara que el classificador, escoltant més, en digui un altre (el desplegable INSTRUMENT el surt marcat; al ratolí,
  «pel nom del canal» i què hi sent el classificador). Un de triat al desplegable hi mana; **Com ho sent** el torna al
  classificador encara que el nom digui un instrument. Aquí, a QUÈ SENT, surt sempre el que sent (i el NOM proposat, el
  seu): si un canal es diu BOMBO però hi sent una veu, es veu (al ratolí: «el nom del canal diu Bombo; hi sent...»).
  Un nom que no diu cap instrument (CH 3) deixa decidir el classificador. La bateria, el classificador només sap que és bateria: quina peça és ho
  diu l'espectre, comparant els canals entre ells (el bombo, el que té més greus; el charles, més aguts; la caixa, la
  que s'assembla més a una caixa; aeris i toms, pels aguts). Amb tota la banda tocant, cada micro sent els altres: només
  compten els moments en què el canal sona fort. Provat amb el multipista d'un concert (17 canals, a mig concert): en 3
  minuts, n'encerta 13-15. Amb el ratolí sobre una fila, què n'ha dit el classificador. El que sent no passa mai pel so:
  s'escolta al costat, i la latència no hi compta.
- **Processa els canals** (Canal → Processa els canals..., una altra finestra, amb el mateix que s'ha sentit): per a cada
  canal que sona, el so de partida (els faders, no: els porta la **MESCLA AUTO**). Si no se sap què és, receptes
  genèriques (sense LO CUT).
  - **LO CUT** de l'instrument, una mica agressiu (en directe, el greu que no és de l'instrument és sang i retorn): el de
    la recepta un terç d'octava amunt (veu 125 Hz, caixa 100, guitarra elèctrica 115, charles 320...), menys al
    **bombo, als baixos i als timbals**, que viuen del greu (bombo 30, baix 30, contrabaix 35).
  - **GATE** de la WING, amb el llindar entre la sang (el que sent el micro quan el seu instrument calla) i els cops;
    porta per al bombo, la caixa i els toms, expansor per a la resta.
  - **EQ de partida** (la columna EQ, amb la corba; amb el ratolí a sobre, les bandes): una recepta per instrument amb
    **talls on sobra**, segons el que sent (el motor mira l'espectre del canal a sisens d'octava i talla on fa un bony:
    la caixa del bombo, el fang i la duresa de la veu, el bum d'una acústica...; com més sobresurt, més fort, fins a
    -4/-8 dB), i **realços suaus** (+2/+4 dB: el clic del bombo, la presència, l'aire) que **s'adapten al que se
    sent**: si a la zona hi falta, més (fins a 1,5 vegades); si ja n'hi ha una mica, menys; si ja sobresurt o hi ha un
    tall a prop, res. Una mica més forta que les receptes tal com són (per 1,3: `kEqBite`). **Segons l'estil:** el perfil
    de PRIORITATS (Rock, Pop, Jazz...) també tria l'EQ i el LO CUT de partida, perquè no és igual un bombo de pop actual
    (subgreus a 55 Hz, buidat a 350, clic a 4,5 kHz) que un de jazz (rodó a 90 Hz, sense clic ni buidat). Cada perfil
    té les seves receptes per als instruments que hi canvien (al Metal, molt de clic al bombo; al Reggae, el baix rodó i
    fosc i la guitarra del contratemps prima; a la Xerrada, la paraula sense el ressò del pit...) i, per a la resta, les
    de sempre més suaus (Jazz, Clàssica) o amb més aire (Pop, Electrònica). Un perfil teu fa servir l'EQ del perfil d'on
    surt. L'estil el diu el control al motor (si n'hi ha diversos, el de l'últim que l'ha canviat).
  - **TRIM** i **COMP**, en aquest ordre: primer el TRIM porta **els pics dels moments forts al NIVELL** (a dalt: per
    defecte -12 dBFS de pic; el pic típic d'un moment fort, el 95è percentil del de cada quart de segon, perquè un cop
    solt no ho decideixi); després el compressor de la WING amb una recepta per instrument (ràtio, atac, alliberament,
    knee i quant n'ha de treure als moments forts: veu 5 dB, veu parlada 6, baix 5, bombo i caixa 4, piano 3; charles,
    pandereta i públic, res), amb el llindar que fa aquesta reducció (es busca fent anar el mateix compressor, amb el
    seu atac i alliberament, sobre el que ha sentit) i el **GAIN** del compressor que **en deixa sortir els pics com hi
    entren** (també torna el que hi treuen el LO CUT i l'EQ; aquí, amb una estimació de l'EQ: ±1,5 dB; els AUTOAJUST,
    amb el so filtrat de debò). Si el TRIM (-24..+24 dB) no hi arriba, la fila ho diu en vermell (el que falta: cal
    tocar el previ). Sense el TRIM marcat a APLICA, el llindar es calcula amb el TRIM d'ara.
  - **PRIORITATS...** (també Canal → Prioritats de la mescla...): el perfil, que tria l'estil de l'EQ i del LO CUT de
    partida, i la taula de la MESCLA AUTO: on va cada instrument respecte de la veu principal (el que se sent: l'RMS dels
    moments forts amb la ponderació K dels loudness meters): veu principal 0, bombo -4, caixa i baix -5, piano i saxo -6,
    veus de cor -6, guitarres -6/-7, teclats -7/-8, toms -8, aeris -10, charles -14, públic -18; si no se sap què és, -10. Surt d'un **PERFIL**:
    els de fàbrica són Per defecte (pop-rock), Rock, Pop, Metal, Jazz, Big band, Acústic / cantautor, Folk /
    tradicional, Funk / soul, Llatí (salsa, cúmbia), Reggae, Electrònica, Clàssica (cor i orquestra), Gospel, Orquestra
    de ball (festa major), Teatre / musical, Xerrada / conferència i Missa / celebració (cadascun diu què fa: al Jazz, la
    bateria sona pels aeris i el contrabaix, el piano i els vents solistes van al davant; a la Xerrada, la paraula a dalt
    i la música de fons...). Cada instrument amb una barra (de -30 a +10 dB respecte de la veu; més amunt, més
    prioritat), ordenats de més prioritat a menys en obrir-la i en canviar de perfil; els retocats, en color i amb el
    del perfil entre parèntesis. Sota el perfil, com sonen l'EQ i el LO CUT de partida de l'estil. Doble clic a una
    barra: la del perfil; **TORNA AL PERFIL**: totes. **DESA COM A...**
    desa la taula d'ara com un perfil teu, amb nom (surten a part, a "Els meus"; un de fàbrica no es pot sobreescriure);
    **ESBORRA**, un dels teus. Canviar de perfil amb retocs sense desar ho pregunta abans. Es desa al control (val per a
    tots els xous) i la MESCLA AUTO i Processa els canals el fan servir de seguida: el botó diu quin perfil (amb *, si està
    retocat).
- **MESCLA AUTO** (el botó verd de dalt de la finestra principal, al costat de GRAVA): mentre és engegada, el motor va
  movent els faders dels canals a poc a poc perquè cada instrument quedi al seu volum respecte de la veu (la taula de
  PRIORITATS d'aquest control). La referència (el volum de la mescla) la pren els **primers 30 s** sense canviar-lo (uns
  pugen i els altres baixen); després es queda, i **cada canal només es mou pels seus canvis**: si el cantant canta més
  fort, baixa la veu, i no puja la resta. Escolta cada canal **abans del fader** (després de l'EQ, el COMP i els
  inserts: el que el fader rep), ponderat K, i només compten els moments en què **la porta del canal obriria** (el pic
  de l'entrada arriba al **llindar de la porta**, encara que la porta sigui apagada): un micro de veu que només sent la
  banda, mentre el cantant no canta, no sona i no es toca. Poseu el llindar per sobre de la sang (Processa els canals o
  l'AUTO del GATE ho fan).
  **Escolta també el main** i hi busca cada canal (el motor té el so de cada un i sap quan arriba al main): el volum
  de cada canal és **el que té al main**, amb el pan, els envios, els busos i el que hi facin (el fader del bus, un
  compressor de bus). Un bombo que va per un bus de bateria a -6 es mescla com sona al main, no com surt del canal. Un
  canal que **no arriba al main** (un CLICK, un micro només per als monitors) no es toca: sota el fader, **A×**
  apagada. **Si toqueu per on arriba un canal al main** (el fader o el mute d'un bus, un envio, un pan), el canal es
  queda on és i el canvi queda com un retoc, igual que si toquéssiu el seu fader: abaixar el bus de la bateria 3 dB
  és voler menys bateria, i la mescla automàtica no la torna a pujar. (El processat d'un bus, l'EQ o el compressor,
  sí que el segueix, com el del canal.) El que mesura és el canal: la caixa que també entra pels ambients es mescla
  amb el canal de la caixa al seu lloc, però al main se sent una mica més forta.
  **Que la banda no tapi la veu:** cada instrument pot estar al seu lloc respecte de la veu i, amb molts, la suma de la
  banda tapar-la. Mentre la veu principal canta (VEU, o la paraula; quan la seva porta obriria), mira al main quanta
  part és la veu i quanta la resta a **1-4 kHz** (on s'entén la lletra). Si la veu queda menys del marge per sobre, **baixa
  tota la banda** a poc a poc (a la mateixa velocitat, com a molt 6 dB); **la veu no la puja mai** (l'acoblament). Quan
  la veu en té de sobres, la banda torna a pujar; mentre la veu calla, es queda com està. Comença passats els 30 s de la
  referència. El marge és del perfil de les PRIORITATS (per defecte +3 dB; Rock +2, Pop +4, Metal +1, Electrònica +1,
  Acústic +5, Orquestra de ball +5, Missa +6, Teatre +7, Xerrada +12; la Clàssica no ho mira: hi manen el cor i
  l'orquestra) o el que trieu (clic dret: **La veu per sobre de la banda**: el del perfil, 0, 3, 6, 10 dB o no ho
  miris). Són xifres de partida, sense mesurar: s'han d'ajustar a l'orella. El clic dret i el text d'ajuda del botó diuen com
  va (la veu, +2,4 dB per sobre de la banda; la banda, -1,8 dB).
  Els canvis són petits i progressius: **cada 3 s** (o 5), **com a molt 1 dB cada 20 s** (o 10, 40, 60), res si hi
  falta menys de mig dB, i cap fader a més de **±6 dB** (o 3, 10) d'on era quan es va engegar (o d'on l'heu deixat): un
  canal que no sona com toca no s'apuja sense fi. **Un fader que toqueu es queda on el deixeu** (para la correcció que
  feia) i **el vostre moviment queda com un retoc** (offset) respecte del que vol la mescla automàtica: es guarda i
  surt sota el fader (+2.0, -4.5), i després el canal es mou mantenint-lo (si aquell instrument sona 3 dB més fort, el
  baixa 3 dB des d'on l'heu deixat). Així la mescla es va posant al gust de qui mescla. No toca els canals en mute,
  tancats (-60 dB o menys) ni els que no han sonat una quarta part dels últims 20 s. L'instrument de
  cada canal: el triat a Reconeix les entrades; si no, el nom de la tira (BOMBO, TOM 2, GTR ACÚS...); si no, el
  reconegut; si no se sap, el genèric. Els seus moviments no fan passos de desfer. Engegada, el botó diu quants canals es mesclen, i
  sota el fader de cada un surt una **A** verda (amb ▲ o ▼ si l'està movent) i, a la dreta, el retoc a mà. Clic dret: la velocitat, cada quan, el
  marge, **Oblida els retocs a mà**, les prioritats i com va (quants es mesclen, quants no sonen prou, quants no
  arriben al main, quants no se sap què són). La velocitat, el pas i el marge es desen al control; obrir un xou l'apaga.

  **APLICA** posa als canals marcats el que es vulgui (LO CUT, GATE, EQ, TRIM i COMP: substitueixen l'EQ i els
  models del GATE i del COMP que hi hagi). **PROCESSA-HO TOT**: tot, a tots els canals que sonen. Es pot desfer. Si es
  canvia el TRIM d'un canal (o l'entrada), el motor torna a començar a escoltar-lo (i en llença els primers 0,3 s, que
  encara podrien ser d'abans). El mateix, canal per canal (AUTOAJUST DEL CANAL) i mòdul per mòdul: els botons
  AUTOAJUST. Les dues finestres
  escolten mentre n'hi ha alguna d'oberta; tancar l'última para d'escoltar.
- **Desfer i refer:** Edita → Desfés (⌘Z) i Refés (⇧⌘Z). Desfà qualsevol canvi del xou (valors, tires, envios,
  inserts, ordre, colors...), fins a 200 passos, també cridar una escena. Moure un fader o girar un potenciòmetre
  seguit és un sol pas. No desfà els solos (no són del xou), la llista d'escenes ni els paràmetres de dins d'un plugin
  (cada plugin té el seu desfer); un plugin tret i tornat a posar amb ⌘Z torna amb els paràmetres que tenia. Obrir un
  xou o fer-ne un de nou esborra la història.
- **El xou** `.clmix` (JSON): Arxiu → Xou nou (⌘N), Obre (⌘O), Desa (⌘S), Desa com a (⇧⌘S) (si el xou encara no té
  fitxer, Desa pregunta on, com Desa com a). És tota la taula i, a dins, les escenes. El xou actual es desa sol i es
  torna a obrir en engegar. **Arxiu → Obre'n un de recent**: els 10 últims xous oberts o desats (el més nou a dalt;
  el que tens obert, marcat; els que ja no hi són, apagats; també surten als recents del Mac); Esborra la llista. Si
  el xou té canvis sense desar, Xou nou, Obre i Obre'n un de recent pregunten abans: Desa, No desis o Cancel·la. (Abans, el fitxer es deia "escena"; els d'abans s'obren igual.)
- **Pantalla de càrrega**: en engegar (mentre s'obre la targeta de so i els plugins del xou) i en obrir un xou o fer-ne
  un des d'una plantilla. Diu el xou, quin plugin s'està obrint i de quina tira ("Carregant els plugins: 3 de 8"), amb
  una barra; mentrestant no es pot tocar res i sona el xou d'abans. Els plugins s'obren d'un en un (al fil de
  missatges, com sempre: els de Waves ho volen així) i el pla nou es fa quan ja hi són tots. En engegar, la finestra
  surt quan el xou és a punt. En obrir un xou, tots els plugins s'obren de nou amb l'estat del fitxer (abans, un plugin
  que ja era obert amb el mateix uid, p. ex. tornant a obrir el mateix xou, es quedava amb l'estat d'abans).
- **Plantilles** `.clmtpl` (el mateix JSON que un xou): xous base que ja surten configurats. **Arxiu → Desa com a
  plantilla...** desa la taula d'ara tal com està (tires, rutes, inserts amb els plugins, escenes...) amb el nom que
  li posis (si ja n'hi ha una amb aquest nom, pregunta si la substitueix); el xou d'ara no canvia. **Arxiu → Xou nou des
  d'una plantilla** en fa un xou nou: no té fitxer (a dalt: "xou nou (plantilla ...)"), així que **Desa** pregunta on
  (proposa el nom de la plantilla) i la plantilla no es trepitja mai. Per canviar-ne una: xou nou des d'ella, els
  canvis i Desa com a plantilla... amb el mateix nom. Són a `~/Documents/Console Lab Mixer/Plantilles` (Mostra la
  carpeta de les plantilles, al mateix submenú: per esborrar-les o canviar-los el nom). Una plantilla oberta amb
  Obre... també fa un xou nou. No van als recents.
- **Escenes** (menú **Escenes**, ⌘E; o clic a l'indicador ESCENA / TC, a dalt, sota GRAVA, SOLO i DIM). El xou té **escenes** (les
  cançons) i cada escena, **parts** (les sub-escenes: les parts de la cançó). Cada part és una foto de la taula amb:
  - el seu **abast** (què crida): una graella de tires × paràmetres (ENTRADA: trim, fase, LC / HC; GATE; EQ; DINÀMICA;
    INSERTS: els plugins i els efectes, amb els seus paràmetres; DELAY; ENVIOS, i el mode dels busos; FADER; PAN; MUTE; NOM I
    COLOR) i E/S (què surt per cada sortida) i GRAVACIÓ (les fonts). La fila **TOTES LES TIRES** els canvia a
    totes (i val per a les tires que es facin després); cada tira pot tenir els seus. Així, una part pot cridar només
    els MUTE (la columna MUTE a TOTES), només un efecte (INSERTS a la tira del retorn de la reverb) o els MUTE de totes
    i el FADER d'unes quantes. Clic a una casella (arrossegant, les del costat), al nom (la fila sencera) o al títol
    d'una columna (aquell paràmetre a totes). Un punt a TOTES: alguna tira el té diferent; una S taronja: és SAFE i no
    canviarà. Una part nova (amb **+ PART** o **+ ESCENA**) neix **sense res a l'abast**: cridar-la no canvia res fins
    que hi triïs què crida (les parts dels xous d'abans es queden com eren). Les tires no es creen ni s'esborren: l'entrada física i mono / estèreo no canvien,
    les tires noves no es toquen i les esborrades no tornen. Un envio que ara faria un bucle no s'hi posa.
  - si vol, una hora de **timecode** (hh:mm:ss:ff; **ARA** hi posa el que arriba). Les parts **s'ordenen soles per
    l'hora** en acabar d'escriure-la; les que no en tenen van darrere de la d'abans. Si el timecode mira tot el xou,
    també les escenes (per la seva primera hora). ▲ ▼ no passen una part per davant d'una d'hora més baixa. Els xous
    d'abans s'ordenen en obrir-los.

  Els **plugins** tornen amb l'estat de la part (com un preset: és el mateix plugin, i només se li canvia si és
  diferent). **RECALL SAFE**: el que és SAFE no canvia mai en cridar una escena, encara que sigui a l'abast. La pestanya
  RECALL SAFE té la mateixa graella: la fila TOTES val per a totes les tires (p. ex. tots els MUTE, o els NOMS) i, a
  sota, cada tira (uns paràmetres o la fila sencera); i E/S i GRAVACIÓ. **TOT SAFE** / **CAP SAFE**. A la
  pàgina CANAL, el botó **SAFE** fa la tira sencera (o res); si només en són uns paràmetres, és a mig color.

  A la finestra, a dalt: **◀ ANTERIOR**, **GO ▶** (la part següent; a l'última, la primera de l'escena següent; també
  ⌘G i ⇧⌘G; la triada de la llista hi passa, i **DESA AQUÍ** desa a la cridada), l'escena d'ara, el timecode que arriba i **SEGUEIX EL TIMECODE**. Pestanya **ESCENES**: la llista (doble
  clic: la crida), **+ ESCENA** (una de nova amb la taula d'ara), **+ PART** (una part nova després de la triada, amb la
  taula d'ara), **DESA AQUÍ** (la taula d'ara a la part triada; l'abast i el timecode es queden), **CRIDA**, ▲ ▼ i
  **ESBORRA**; a la dreta, el nom, el Program Change (una escena) o el timecode i l'abast (una part). Cridar una escena
  es pot desfer (⌘Z). Les escenes es desen amb el xou.

  **MIDI · TIMECODE** (o Escenes → MIDI i timecode...):
  - **ENTRADA MIDI**: cap (per defecte), totes o una; el **CANAL** del Program Change (o tots).
  - **PROGRAM CHANGE** n (1-128; amb el banc, CC 0, de 128 en 128) crida l'escena que té posat aquest número o, si no,
    la de la posició n (la seva primera part).
  - **MSC** (MIDI Show Control, el que fan servir QLab i els programes de teatre): GO amb el cue "3" crida l'escena 3;
    "3.2", la part 2 de l'escena 3; GO sense número, la següent.
  - **LTC** (l'àudio del timecode) per una entrada de la targeta (no la facis servir en cap canal), i **MTC** per
    l'entrada MIDI. Es reconeixen 24, 25, 29,97 DF i 30 fps (la freqüència la diu el mateix timecode). L'LTC es llegeix
    a qualsevol nivell (des de -40 dBFS) i amb la fase girada.
  - **EL TIMECODE MIRA**: les parts de l'escena d'ara (cada cançó amb el seu timecode, p. ex. des de 00:00:00:00) o
    tot el xou (cada cançó a una hora diferent).

  Mentre arriba timecode i SEGUEIX EL TIMECODE és encès, es crida la part amb l'hora més alta que ja ha passat, quan
  canvia (si el timecode salta enrere, també). Cridar una part a mà (o pel MIDI) mana fins que el timecode arriba a una
  altra part.
- **El plugin CLM Generador LTC** (VST3, AU i app autònoma; `plugins/ltcgen/`): fa LTC per a un DAW, per a un
  altre equip o per a les escenes d'aquí. Tres modes: **Lliure** (MARXA / ATURA des de l'**hora d'inici**; ATURA fa
  pausa i TORNA A L'INICI hi torna), **Segueix el DAW** (el cursor del DAW més l'**hora al zero del DAW**, p. ex.
  01:00:00:00; calla quan el DAW s'atura i salta quan es localitza) i **Hora del dia** (el rellotge del Mac; si la
  targeta se'n separa més de 2 fotogrames s'hi torna a lligar, menys en exportar). Freqüències: 23,976, 24, 25,
  29,97 DF, 29,97 ND i 30. **Sortida**: tots els canals, o només el canal 1 o el 2 (els altres en silenci); el que
  entra no surt. **Nivell** en dBFS (-12 per defecte). Els flancs pugen en 25 µs (el que diu la norma), sense aliàsing,
  i hi ha el bit de correcció de polaritat. Es compila amb la resta i es copia sol a `~/Library/Audio/Plug-Ins`
  (VST3 i Components); l'app autònoma és a `build/CLMLtcGen_artefacts/Debug/Standalone/`. Al DAW va com a efecte en
  un **auxiliar** (a Logic, en una pista d'àudio sense regions no sona: Logic no la processa). Diu que té la **cua infinita**: si no, Logic (i d'altres) deixa de cridar els efectes
  quan l'entrada és en silenci (una pista sense regions) i no en sortia res. Després de recompilar-lo, cal tancar i
  tornar a obrir el DAW.
- **Targetes de so** (Motor → Targetes de so..., a la pantalla del motor): dues columnes, **ENTRADES** (d'on venen) i **SORTIDES** (per on
  surten). A cada una, marca les targetes que hi vols i posa-les en ordre amb ▲ ▼ (les marcades van a dalt, amb el
  número i els canals que els tocaran: "1 · BlackHole 64ch IN 1-64"). Una targeta pot ser a totes dues columnes o
  només a una: p. ex. BlackHole només a ENTRADES (IN 1-64) i la UMC només a SORTIDES (OUT 1-4). **APLICAR** (s'encén
  quan hi ha canvis) les fa sonar:
  - **una sola targeta** (la mateixa a les dues columnes, o només a una): aquella, amb les entrades i les sortides de
    les columnes on és;
  - **dues o més**: un dispositiu agregat de CoreAudio (privat: només el veu l'app; com els d'Audio MIDI Setup). Una fa
    de **rellotge** i les altres hi corregeixen la deriva (millor si van sincronitzades per word clock o ADAT).
    **Totes van a la mateixa freqüència:** l'agregat només canvia la del rellotge, i les altres es quedarien a la seva
    (convertides); per això l'app hi posa la de la taula a totes, en canviar-la (Targetes de so) i cada vegada que
    s'obre la targeta (`multicard::syncRates`). P. ex. el BlackHole passa a 96 kHz amb la taula a 96 kHz. Si una no la
    pot fer, ho diu (i aquella, l'agregat la converteix).
    L'agregat porta totes les marcades, i el Mac hi posa entrades i sortides en un sol ordre; l'app les renumera en
    obrir la targeta (`multicard::channelMap`), cada columna en el seu ordre, i els canals d'una targeta que no és a la
    columna no es fan servir (no costa res al fil d'àudio). Es recorda: en engegar, es torna a fer (les configuracions
    d'abans: entrades i sortides de totes, en l'ordre de l'agregat). Només al Mac.

  En obrir-la, les columnes diuen el que sona ara (sense agregat: la targeta d'entrada i la de sortida). A sota, la
  **freqüència** i el **buffer** (en mostres i en ms) de la targeta d'ara: s'apliquen en triar-los.
- **Gravar:** el botó **● GRAVA** de la barra de dalt (o Arxiu → Grava, ⌘R) comença i para; gravant, és vermell i diu
  el temps. **Arxiu → Gravació...** (o clic dret al botó): les **fonts** (qualsevol tira: el main, les matrius, els
  busos, els canals; cadascuna POST fader, PRE fader o ENTRADA, és a dir, multipista), la **carpeta** i el **format**
  (WAV 24 bits o 32 bits en coma flotant). Cada font és un fitxer (estèreo; mono si la presa és mono: l'entrada o el
  PRE d'un canal mono), i totes queden alineades entre elles (amb la latència compensada, com les sortides). Cada presa
  va a una carpeta nova amb el nom del xou i l'hora (per defecte, a Música/Console Lab Mixer). Les fonts són del
  xou; per defecte, el main. L'àudio passa al disc des d'un altre fil, amb 4 s de coixí: si el disc no arriba, ho
  diu (blocs perduts). Si la targeta canvia de freqüència, la presa s'acaba.
- **LATÈNCIA** a dalt a la dreta, sota el mesurador de CPU: el total de l'entrada a la sortida i, a sota, de què surt: **targeta** (entrada i
  sortida, cadascuna amb el buffer, la latència que diu el dispositiu i el marge de seguretat; amb una targeta
  d'entrada i una altra de sortida, JUCE hi afegeix un buffer per sincronitzar-les) i **plugins**: quants plugins i
  efectes nostres hi ha encesos als inserts i la latència que hi afegeix el mesclador (plugins, efectes amb latència,
  1176 i compensació, fins a les sortides), p. ex. "3 plugins · 1,2 ms". Si no n'hi ha cap, "sense
  plugins" (o "mesclador ..." si la latència ve d'un 1176 (circuit) d'un lloc de dinàmica). En vermell si passa de
  10 ms. Deixant-hi el ratolí a sobre, el detall: el nom de la targeta i, de l'entrada i de la sortida, quant és el
  buffer i quant el dispositiu (el que diu el driver). Un dispositiu virtual que corregeix els altaveus o els cascos
  (SoundID Reference, p. ex.) hi suma la latència del seu filtre, i encara la de la targeta real per on surt, que no es
  veu des d'aquí.
  `"Console Lab Mixer" --latency-info` diu la de la targeta de la configuració.
- **CPU** a la barra de dalt: ÀUDIO (de mitjana), BUFFER (el bloc més lent: al 100 % hi ha un tall), INTERF. (la
  interfície) i els **talls que se senten**. Cada bloc porta l'hora de la targeta: si entre dos blocs avança més del
  que duren les mostres, n'hi ha que no han sonat. Compten els de 3 mostres o més (quan la targeta arriba tard, és un
  buffer sencer o més); els salts d'una o dues mostres (la targeta que ajusta el rellotge, sobretot en un agregat) no
  se senten i no compten. Deixant-hi el ratolí a sobre: l'últim tall i el més llarg (en mostres), els salts petits i
  els avisos del controlador (xruns). Clic: a zero (`ui/AudioBlockLoad.h`). A Windows, cap targeta no diu l'hora dels
  blocs (l'ASIO de JUCE no la passa): els talls són els blocs que han trigat més del que duren (BUFFER per sobre del
  100 %; amb l'ASIO, un tall), i un tall que no sigui culpa del motor no es veu. Si la targeta té un buffer de
  seguretat (RME, Focusrite "Safe mode", MOTU), en compta de més. Amb l'**ASIO CLM** (la xarxa), els talls els compta
  la xarxa: els blocs del motor que algú ha llegit abans que hi fossin (vegeu "A Windows: l'ASIO CLM"); un bloc que
  triga una mica més del que dura no ho és (la xarxa hi té marge: un bloc més si la targeta va pel pont amb correcció
  de deriva, 128 mostres; si és la mestra, el seu buffer i uns 3 ms).
  - **Registre de talls** (`talls.log`, al costat de la configuració: `~/Library/Application Support/Console Lab
    Mixer/`; a Windows, `%APPDATA%\Console Lab Mixer\`): el motor hi apunta cada tall que se sent (i, un per segon, els
    blocs que triguen més del que duren; a Windows, amb una ASIO que no és la CLM, aquests ja són talls, i diu quant
    ha trigat el bloc i per què; amb la CLM, el tall és l'avís de la xarxa, uns blocs després, i diu quin bloc ha fet
    tard: si ha començat tard, el sistema n'ha despertat tard el fil; si ha trigat, un fil o una tira, i si la tira
    sol trigar molt menys, el sistema ha aturat el fil enmig). De
    cada un: els últims blocs (el marge que quedava en començar, el que ha trigat, el marge en acabar, l'estona que ha
    esperat els altres fils, la tira més lenta), què en diu (el bloc d'abans ha acabat massa just, i per què: ha
    començat tard, ha trigat més del normal, un fil, una tira; o el motor ha anat bé i el salt és de la targeta o del
    sistema; i si s'ha encallat) i què ha fet el motor els 3 segons d'abans (ordres dels controls, plans nous, plugins
    que s'obren, desats, canvis de fils). A les ràfegues, un de sencer per segon i els altres en una línia
    (`src/TallsLog.h`).
  - **Encallat** (el que s'hi va veure, a 96 kHz / 64 en un MacBook Air M2 amb BlackHole + UMC404HD i REAPER): CoreAudio
    vol cada bloc uns 0,2 ms abans de l'hora. Normalment queden 0,45 ms; un salt de fora (el motor anava bé) i, després,
    cada bloc comença més tard i triga més (els nuclis s'han refredat), torna a arribar tard i CoreAudio en salta 7 de
    cada 8 (448 mostres de cada 512) durant desenes de segons. Amb 64 mostres el marge és d'uns 0,3 ms; amb 96 o 128
    el bloc és més llarg i se'n surt (provat: una hora a 128 i dues a 96, cap tall). La latència dels plugins (p. ex.
    un Pro-DS amb lookahead) ja és molt més gran. Compilar mentre sona a 64 també l'encalla (tots els nuclis ocupats).
  - **Entrada i sortida a targetes diferents** (p. ex. BlackHole d'entrada i una UMC de sortida): JUCE les uneix amb un
    coixí d'un sol buffer, i cada una va amb el seu rellotge. Patina molt abans del 100 %: amb 64 mostres, un sol bloc
    al 50 % (en cridar una escena, o el DAW que treballa) ja fa talls, i al 70 % s'hi pot quedar enganxat (milers en
    10 s). Aquests talls no surten a l'hora dels blocs: el mesurador compta els avisos del controlador, i el text
    d'ajuda (i Motor → Targetes de so) diu com treure'ls: marcar l'una a ENTRADES i l'altra a SORTIDES i
    APLICAR (en fa un agregat), amb la de sortida de rellotge. Amb l'agregat, la mateixa punta del 50 % no fa cap tall.
- Els textos d'ajuda (deixant el ratolí sobre un botó) ara surten: abans l'app no en mostrava cap.

## Xarxa d'àudio (com un Dante dins el Mac)

Un driver de CoreAudio propi (`xarxa/`) per connectar programes i targetes de so entre ells i amb el mesclador, sense
BlackHoles. Es gestiona amb una app petita a part (**Console Lab Xarxa**, la matriu). Al Mac; a Windows, la mateixa
xarxa amb un ASIO (vegeu "A Windows: l'ASIO CLM", al final d'aquesta secció).

- **Un sol dispositiu, "CLM"**, per a tots els programes: cada un el tria com una targeta més.
- **Les sortides són de cada programa.** El driver distingeix sol qui treu cada so (com els aparells de Dante a la
  xarxa: un programa hi apareix quan hi treu so, pel bundle de l'app), i cada un té les seves 64 sortides, encara que
  tots escriguin les mateixes sortides del mateix dispositiu. Els que només veuen CLM (el macOS hi dona d'alta tots els
  processos que fan so: el navegador, el Centre de control...) no hi surten fins que hi treuen alguna cosa.
- **Les entrades de CLM són les mateixes per a tothom** (64; el CoreAudio llegeix l'entrada d'un dispositiu una sola
  vegada per a totes les apps que la fan servir). Cada programa fa servir les que vol: p. ex. el mesclador l'1-32 i el
  REAPER (per gravar) el 33-64.
- **Entrades pròpies:** un programa també pot tenir el seu dispositiu, p. ex. **«CLM · REAPER»** (fins a 16), amb 64
  entrades que són només seves (destinacions de la xarxa, com les de CLM) i 64 sortides, que fan el mateix que les de
  CLM. El programa el tria en lloc de CLM (o només per a l'entrada, si l'app ho deixa). El dispositiu porta el nom del
  programa (si se'l canvia, també canvia) i el seu UID no canvia mai (`CLMXarxa:` i el bundle), i per això les apps
  el recorden.
- **Les targetes de so també hi poden ser** (fins a 16, 256 canals en total, 64 per targeta): les seves entrades són
  fonts (com les sortides d'un programa) i les seves sortides, destinacions (com les entrades de CLM). Les passa el
  **servei de les targetes** (Console Lab Xarxa Servei, sense finestra: l'engega el sistema en entrar i torna a engegar
  si cau, com un aparell de Dante que sempre és a la xarxa).
- **El rellotge:** una de les targetes pot ser la **mestra**: tota la xarxa va amb el seu rellotge, i el que hi entra o
  en surt hi va a la mostra (sense conversió). Les altres van amb **correcció de deriva** (un remostreig que segueix la
  diferència entre els rellotges, uns -95 dB). Sense mestra, la xarxa va amb el rellotge del Mac.
- **Rutes com al Dante:** cada destinació rep una sola font, i una font pot anar a moltes destinacions. Les rutes
  canvien al moment, mentre sona, i es recorden pel programa o la targeta: quan el REAPER es tanca i es torna a obrir, o
  la targeta es torna a connectar, tot torna a anar on anava. També es poden fer abans que el programa hagi obert CLM.
- Si un programa obre CLM des de dos llocs (dos clients del mateix procés), el que treuen se suma. Una segona còpia de
  la mateixa app és un altre programa ("... #2").
- **Una sola freqüència** (de 44,1 a 192 kHz) per a tota la xarxa; el servei hi posa les targetes. Si un programa canvia
  la freqüència de CLM, canvia per a tots.
- **Latència:** entre programes, la d'un cable (el buffer de sortida d'un i el d'entrada de l'altre: el driver no hi
  afegeix res). Una targeta hi afegeix el pont del servei: uns 10-15 ms (buffer de 128).
- Si una font s'atura, les destinacions on anava tenen silenci (no es repeteix l'últim tros).
- La configuració (rutes, noms, targetes, la mestra, la freqüència) la desa el CoreAudio: hi és en engegar el Mac,
  encara que el gestor no estigui obert.

**El gestor** (`Console Lab Xarxa.app`, al costat de les altres apps; també l'obre "Configura..." de Configuració
d'Àudio MIDI):

- La matriu: les fonts a dalt (els programes que treuen so per CLM, les targetes de la xarxa i els programes tancats que
  tenen rutes o dispositiu propi; amb un punt: verd, sona; groc, obert i callat; gris, tancat o no hi és; vermell,
  error) i les destinacions a l'esquerra (les entrades de CLM, les dels programes amb dispositiu propi, «CLM · REAPER ·
  entrades», i les sortides de cada targeta). Un clic connecta o desconnecta; **majúscules + clic**, tota la diagonal
  des d'aquella casella fins al final (p. ex. 1-64 → 1-64 de cop; si la casella ja era connectada, la desconnecta; si en
  vols menys, tria'n menys a «Canals per programa»). Un clic al nom d'un grup el plega, tant si és de fonts com de
  destinacions: una font plegada ensenya, a cada destinació, quin canal del grup hi arriba; una destinació plegada queda
  en una fila que ensenya, a cada canal de font, a quina entrada (o sortida) del grup va («3+»: a la 3 i a més), i
  quantes n'hi ha de connectades. Botó dret al nom d'una font: canviar-ne el nom, **donar-li entrades pròpies** (el
  dispositiu «CLM · nom») o treure-les-hi, desconnectar-ho tot, oblidar el programa o treure la targeta. Botó dret a una
  destinació: desconnectar-la (o tot el grup), plegar el grup i, si són les d'un programa, treure-li el dispositiu.
- **Freqüència** (la de tota la xarxa), **Rellotge** (el de la xarxa: l'intern del Mac o una de les targetes, la
  mestra), **Canals per programa** (quants se'n veuen: 8, 16, 32 o 64; d'entrada, 64) i **Targetes…** (quines del Mac
  són a la xarxa, i la **font de rellotge de cada targeta**: interna, word clock, ADAT..., com a Configuració d'Àudio
  MIDI; només les que en tenen més d'una). A la dreta, l'estat: programes oberts, rutes, si el rellotge encara espera la
  targeta i si el servei de les targetes no és engegat.

**Instal·lar:** `tools/instal_xarxa.sh` (el de Debug; `tools/instal_xarxa.sh Release`, el de Release; `--treu`, ho
treu). Instal·la el driver i deixa el servei de les targetes al launchd (`~/Library/LaunchAgents`). Demana la contrasenya
d'administrador i reinicia el CoreAudio: totes les apps perden el so uns segons. Cada vegada que es recompila el
driver, cal tornar-lo a instal·lar (el servei, en tornar a instal·lar, també es reinicia). La primera vegada que el
servei obre una targeta, macOS demana permís per al micròfon (per a "Console Lab Xarxa Servei").

**L'eina `clmxarxa`** (al costat de les apps; l'instal·lador la posa a `/usr/local/bin`): el mateix des del terminal.
Els programes es diuen pel nom de l'app o pel bundle, les targetes pel nom; els canals es compten des de 1:

```
clmxarxa                                    l'estat: els programes, les targetes (i el rellotge) i les rutes
clmxarxa ruta REAPER:1 1 16                 REAPER OUT 1-16 → CLM IN 1-16
clmxarxa ruta "Console Lab Mixer Motor:1" 33 8   motor OUT 1-8 → CLM IN 33-40
clmxarxa ruta Scarlett:1 41 8               Scarlett IN 1-8 → CLM IN 41-48
clmxarxa ruta "Console Lab Mixer Motor:1" Scarlett:1 2   motor OUT 1-2 → Scarlett OUT 1-2
clmxarxa ruta com.cockos.reaper:1 1 16      pel bundle (també si encara no ha obert CLM)
clmxarxa entrades REAPER si                 el seu dispositiu, «CLM · REAPER» (no: el treu)
clmxarxa ruta "Console Lab Mixer Motor:1" REAPER:1 2   motor OUT 1-2 → les entrades 1-2 del REAPER
clmxarxa desconnecta 1 16                   CLM IN 1-16, sense font (o Scarlett:1 2)
clmxarxa targetes                           les targetes del Mac (* les de la xarxa)
clmxarxa targeta afegeix|treu Scarlett      una targeta a la xarxa, o fora
clmxarxa mestra Scarlett                    el rellotge de la xarxa (o: intern)
clmxarxa nom REAPER "DAW"                   el nom que es veu ("" el treu)
clmxarxa oblida REAPER                      les seves rutes, el seu nom i el seu dispositiu
clmxarxa freq 96000
```

**Per dins:**

- El driver és un AudioServerPlugIn (`xarxa/XarxaDriver.cpp`), el carrega el `coreaudiod`. Cada procés que veu CLM és
  un client (el driver en sap el bundle i el pid) i l'amfitrió crida `ProcessOutput` per a cada un que hi treu so, amb
  el que treu aquell client (abans de barrejar-lo amb els altres). Qui sona es veu aquí (l'hora de l'últim
  `ProcessOutput`): el `coreaudiod` no passa l'ID del client a `StartIO`. L'entrada, en canvi, la llegeix una sola vegada per a tots
  (`ReadInput`): per això les entrades són compartides (la primera versió, amb entrades per programa, ho va ensenyar a
  la prova: cada app rebia la d'una altra a estones). Cada font té un anell, indexat per l'hora de la xarxa
  (`XarxaRing.h`), i cada destinació llegeix de l'anell de la seva font a l'hora d'entrada. El fil d'E/S no bloqueja ni
  reserva memòria; el que es treu s'allibera 2 s després.
- Els dispositius propis: el driver en publica un per a cada programa que en té (apareixen i desapareixen amb la
  configuració, i l'amfitrió se n'assabenta). Les seves entrades són destinacions com les de CLM (cada una llegeix de la
  seva font); les sortides, com les de CLM, van a l'anell del client que les treu. Un procés que obre CLM i el seu
  dispositiu és un sol programa.
- Les targetes passen per un segon dispositiu, amagat (**CLM Targetes**, 256 entrades i 256 sortides, només per al
  servei): les seves sortides són les entrades de les targetes (una darrere l'altra) i les seves entrades, les sortides.
- El canvi de freqüència: el driver demana a l'amfitrió que reconfiguri tots els seus dispositius, i cada un porta la
  seva freqüència, que canvia només quan l'amfitrió el reconfigura a ell (el rellotge, amb el primer). L'amfitrió
  compara cada dispositiu abans i després; si un ja tenia la freqüència nova perquè un altre l'havia canviada primer,
  no el refeia i es quedava amb el format vell. Al **CLM Targetes**, això encallava el servei en engegar-lo (la targeta
  quedava en vermell). El servei tampoc no l'engega fins que el driver hi té la freqüència nova.
- El rellotge: el servei passa al driver, cada 100 ms, on és la targeta mestra (una mostra i la seva hora) i quants
  ticks fa cada mostra (`kPropClock`); la xarxa és la mateixa línia de temps més un offset fix. La mestra passa per dos
  anells indexats per l'hora (a la mostra, amb un retard fix); les altres, pel pont amb correcció de deriva
  (`XarxaPont.h`: un sinc enfinestrat de 48 coeficients i un llaç PI sobre el retard, estimat amb les hores de cada
  costat).
- La configuració es llegeix i s'escriu sencera com una propietat del driver (`kPropConfig`; des d'una app,
  `XarxaClient.h`), i el driver la valida (`normalize`, a `Xarxa.h`). El servei hi escriu el seu estat cada segon
  (`kPropService`): el gestor en treu si sona cada targeta, la deriva i els talls.

### A Windows: l'ASIO CLM

(Preparat i compilat des del Mac amb MinGW, però **encara no provat a Windows**.) La xarxa és la mateixa (la configuració, les rutes, la
matriu del gestor, el servei de les targetes, `clmxarxa`), però **CLM és un controlador ASIO** (`xarxa/win/`):

- Només el veuen els programes ASIO (el mesclador, REAPER, Cubase...). Un dispositiu que vegin tots els programes
  (WDM) seria un driver del nucli de Windows, signat per Microsoft.
- Cada programa que tria l'ASIO «CLM» el carrega dins seu (`ConsoleLabXarxa.dll`), i tots es troben a la memòria
  compartida de la sessió (`xarxa/XarxaComu.h`: l'anell de les sortides de cada programa i de les entrades de cada
  targeta, les rutes, el rellotge, la configuració i l'estat del servei). És el que al Mac fa el coreaudiod.
- Un programa és el nom de l'executable sense `.exe` ("reaper"); la segona còpia, "reaper #2". Fins a 32 programes
  amb CLM obert alhora. Si un peta sense tancar CLM, en surt sol.
- 64 entrades i 64 sortides. Les entrades són les de CLM (les de tothom) o, si el programa té **entrades pròpies**,
  les seves: a Windows no hi ha dispositius «CLM · REAPER» (un ASIO no en pot publicar d'altres); el menú de la matriu
  les hi dona o les hi treu, i les entrades del seu ASIO canvien al moment.
- El buffer, de 32 a 2048 (potències de 2), el tria cada programa. La latència entre programes és la d'un cable (el
  buffer de sortida d'un i el d'entrada de l'altre), com al Mac. Cada ASIO té un fil en temps real (MMCSS, "Pro
  Audio") que es desperta al ritme de la xarxa: un temporitzador d'alta resolució i, els últims 0,2 ms, espera activa.
- La freqüència és la de tota la xarxa: si un programa la canvia, canvia per a tots, i els altres tornen a obrir
  l'ASIO sols (l'ASIO els ho demana).
- El rellotge: el del sistema (QueryPerformanceCounter) o el de la targeta mestra, que hi posa el servei.
- **Els talls:** cada programa escriu un buffer per endavant i tothom llegeix mostres d'abans d'ara. Si quan algú
  llegeix les sortides d'un programa encara no hi són, el programa ha fet tard i s'han perdut: ho compta qui llegeix
  (el servei, un altre ASIO), i el programa mateix si salta cicles; mentre sona, i un cop encara que el llegeixin
  diversos. L'ASIO CLM n'avisa el seu programa (`kAsioOverload`): el mesclador ho mostra com a talls, i REAPER o
  Cubase, com els seus avisos. (La memòria compartida és la versió 2: cal tancar tots els programes amb CLM i el
  servei, i instal·lar-ho tot de nou.)
- La configuració la desa qui la canvia, a `%APPDATA%\Console Lab\Xarxa\xarxa.json`. La memòria compartida només hi és
  mentre algun programa de la xarxa és obert; el primer que l'obre la torna a fer amb la configuració desada.
- **El servei de les targetes** (`Console Lab Xarxa Servei.exe`, sense finestra; Windows l'engega en entrar) obre les
  targetes amb JUCE: els ASIO i les entrades i sortides de Windows (WASAPI compartit: cada una és una targeta). Dels
  ASIO només obre els de la configuració (obrir-ne un per saber-ne els canals el trauria al programa que el fes
  servir: molts ASIO només admeten un programa); els canals se saben quan l'obre, i si en té menys dels de la
  configuració, la corregeix. La mestra ha d'anar a la freqüència de la xarxa; les altres, si no hi poden anar, van a
  la seva i el pont la converteix. JUCE no dona l'hora del maquinari de cada cicle: el servei la treu de l'hora en què
  arriben, filtrada (`TimeFilter`, a `XarxaPont.h`). Latència d'una targeta: dues vegades el seu buffer i uns 3 ms
  (més, amb correcció de deriva). El registre: `%APPDATA%\Console Lab\Xarxa\servei.log`.
- La font de rellotge de cada targeta no es tria des del gestor (cada ASIO té el seu tauler). El tauler de l'ASIO CLM
  obre el gestor.
- Només de 64 bits (els programes de 32 bits no el veuen).
- **Instal·lar** (PowerShell com a administrador; abans, tanca els programes que tinguin l'ASIO CLM obert):
  `powershell -ExecutionPolicy Bypass -File tools\instal_xarxa.ps1` (el de Release; `... instal_xarxa.ps1 Debug`, el de
  Debug; `-Treu`, ho treu). Ho copia a `C:\Program Files\Console Lab\Xarxa`, registra l'ASIO (regsvr32), deixa el servei
  a l'inici de la sessió (engegat com a l'usuari) i posa `clmxarxa` al PATH. Prova de punta a punta: `clmxarxa prova`
  (dos programes de prova, cada un amb el seu ASIO CLM).
- L'SDK d'ASIO (el que porta JUCE) és de Steinberg: per donar l'ASIO CLM a altres, cal la seva llicència d'ASIO (o la GPLv3).

## Compilar

Cal Xcode i CMake. JUCE (8.0.13) es baixa sol la primera vegada.

```
./fer.sh                                  # de zero: cmake -B build -G Xcode i compila
cmake --build build                       # les vegades següents
```

Les apps, l'una al costat de l'altra: `build/ConsoleLabMixer_artefacts/Debug/Console Lab Mixer.app` (el control) i
`Console Lab Mixer Motor.app` (el motor). Compilar el control compila també el motor. El nostre codi (-O3) i JUCE
(-O2) van optimitzats també en Debug (per depurar pas a pas: `-DCLMIXER_FAST_DEBUG=OFF`). Si es mouen (a Aplicacions, p. ex.), que vagin juntes: el control busca el motor al seu costat.
A la mateixa carpeta hi ha la xarxa d'àudio: el driver (`ConsoleLabXarxa.driver`), el gestor (`Console Lab
Xarxa.app`), el servei de les targetes (`Console Lab Xarxa Servei.app`) i l'eina `clmxarxa`; el driver i el servei
s'instal·len a part (vegeu "Xarxa d'àudio"). El gestor fa captures amb una xarxa d'exemple:
`"Console Lab Xarxa" --shot fitxer.png [amplada alçada]`.

**Windows** (per provar; des del Mac, amb clang-cl, ja compila tot, però encara no s'ha compilat amb Visual Studio ni provat): Visual Studio 2022 o 2026 amb "Desenvolupament per a
l'escriptori amb C++" (porta CMake; per al 2026 cal CMake 4.2 o més) i Git. Des del "Developer PowerShell for VS". Compileu en **Release**: a MSVC el Debug no optimitza el nostre codi i no arriba a temps.

```
cmake -B build -A x64                     # (agafa el Visual Studio més nou)
cmake --build build --config Release --target ConsoleLabMixer
cmake --build build --config Release --target ConsoleLabXarxa clmxarxa ConsoleLabXarxaGestor ConsoleLabXarxaServei
cmake --build build --config Release --target xarxa_tests    # i des de tests\: ..\build\Release\xarxa_tests.exe
```

**Des del Mac, amb MinGW-w64** (`brew install mingw-w64`): només el que no fa servir JUCE (JUCE 8 no accepta MinGW),
per veure que compila: l'ASIO CLM (`ConsoleLabXarxa.dll`), `clmxarxa.exe`, `xarxa_tests.exe` i `mixer_tests.exe`. Surten
sense dependències de MinGW (es poden copiar tal qual a un Windows):

```
cmake -B build/win -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=tools/mingw-w64.cmake -DJUCE_DIR=build/_deps/juce-src -DCMAKE_BUILD_TYPE=Release
cmake --build build/win -j 8 --target ConsoleLabXarxa clmxarxa xarxa_tests mixer_tests
```

**Des del Mac, amb clang-cl** (el compilador de LLVM que fa com el de Visual Studio): **tot**, també les apps amb JUCE, per
veure que compila abans de provar-ho en un PC (els `.exe` no s'hi poden executar; clang-cl no és MSVC del tot: el que hi
compila gairebé sempre compila amb Visual Studio). Les capçaleres i les biblioteques de Windows les baixa `xwin` (cal
acceptar la llicència de Microsoft; només les de Release):

```
brew install llvm lld xwin
xwin --accept-license splat --output ~/.xwin
cmake -B build/winclang -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=tools/clang-cl-win.cmake -DJUCE_DIR=build/_deps/juce-src -DCMAKE_BUILD_TYPE=Release
cmake --build build/winclang -j 10
```

Les apps: `build\ConsoleLabMixer_artefacts\Release\Console Lab Mixer.exe` i `Console Lab Mixer Motor.exe` (el control
engega el motor del costat). Targetes: ASIO (recomanat), WASAPI o DirectSound. La primera vegada el motor obre l'ASIO de
la targeta (CLM, l'ASIO de la xarxa, només si no n'hi ha cap altre). A la mateixa carpeta, la xarxa d'àudio:
`ConsoleLabXarxa.dll` (l'ASIO CLM), `clmxarxa.exe`, `Console Lab Xarxa.exe` (el gestor) i `Console Lab Xarxa
Servei.exe`; s'instal·len amb `tools\instal_xarxa.ps1` (vegeu "A Windows: l'ASIO CLM").
A Windows, Motor -> Targetes de so és més senzill: el controlador (ASIO, WASAPI o DirectSound), la targeta (o
l'entrada i la sortida, si el controlador les separa), TAULER DE LA TARGETA (el de l'ASIO: sovint el buffer només es tria
allà), la freqüència, el buffer i la latència d'anada i tornada. La primera vegada, si hi ha algun controlador ASIO,
l'obre. Els fils de les tires van en temps real amb MMCSS ("Pro Audio", com els de l'ASIO). Les dues apps demanen a
Windows que no les freni: el motor sol quedar darrere del control i, com que l'ASIO no passa pel so de Windows, el
sistema no sap que sona i el posaria en mode d'eficiència (nuclis lents, freqüència baixa). Als processadors híbrids
(Intel de 12a generació i després, Core Ultra: nuclis P, E i LP-E), els fils de les tires i el de la targeta prefereixen
els nuclis ràpids: cada nivell de feina espera el fil més lent (`src/WinRealtime.cpp`). INTERF. del CPU: en cicles del
processador (`QueryThreadCycleTime`); el temps que dona Windows va a tics de ~15,6 ms i el fil de la interfície, que es
desperta amb un temporitzador just després del tic, no hi sortia mai.
A Windows no hi ha: diverses targetes a la vegada (és un agregat de CoreAudio) ni plugins AU.
El plugin LTC no es copia sol a la carpeta de VST3.

## Proves

- `mixer_tests` (des de `tests/`): el model (xou, envios sense bucles, ordre, copiar i enganxar tires, els GANGS), el so, la dinàmica, la latència, l'RTA, els efectes (fxkit),
  l'EQ contra la Pro-Q 3 de veritat (també les bandes dinàmiques: `tests/proq3_refs.h` i `tests/proq3_dyn_refs.h`), el
  càlcul en paral·lel (igual bit a bit que en sèrie), els canvis mentre sona, les escenes (l'abast per tira i
  paràmetre: només els MUTE, només un efecte; el SAFE per paràmetre; plugins, el fitxer, els abasts d'abans, el timecode) i el timecode (el lector d'LTC amb un LTC generat a les quatre freqüències, MTC, MSC, el
  drop-frame; el generador d'LTC del plugin). Ha de dir TOT CORRECTE.
- `xarxa_tests` (des de `tests/`): el driver de la xarxa d'àudio, sense instal·lar-lo (un amfitrió de mentida, com el
  coreaudiod, amb clients, i cicles d'E/S fets a mà): el dispositiu CLM, cada client el seu programa, la configuració
  validada i desada (i tornar-la a carregar), el so de les sortides d'un programa a les entrades de CLM a la mostra
  (també amb buffers diferents) i res a les entrades sense ruta, dos programes per la mateixa sortida (cada un a la seva
  entrada; tothom llegeix el mateix), el silenci quan la font s'atura, una ruta que canvia mentre sona, dos clients del
  mateix programa (se sumen), una segona còpia d'una app, un programa que es tanca i torna, molts programes al llarg
  del temps, el canvi de freqüència (quan l'amfitrió ho permet), oblidar un programa; les targetes (validades; el so
  pel dispositiu amagat: d'una targeta a CLM, d'un programa i d'una altra targeta a les sortides d'una targeta; treure
  una targeta), el rellotge de la mestra (les marques a l'hora de la targeta, les correccions, tornar a l'intern) i
  l'estat del servei; i el pont amb correcció de deriva, simulat (dos rellotges desviats +100 ppm sense saber-ho i -300
  ppm amb soroll a l'hora dels cicles: cap tall, el llaç troba la deriva, i cada mostra es compara amb el valor exacte:
  uns -95 dB; un agut a 96 kHz; l'escriptor que s'atura i torna). A tot arreu (també a Windows, on no hi ha el driver
  del Mac): el filtre de l'hora dels cicles (cicles de 10 ms amb ±1 ms de soroll, de 128 mostres amb ±150 µs, una
  targeta que s'atura), la configuració com a text (accents, cometes, un locale de coma decimal, textos dolents) i la
  xarxa de Windows (`XarxaComu.h`, en un bloc de memòria normal, com el que comparteixen els ASIO): preparar-la amb la
  configuració desada, cada procés el seu programa ("reaper #2"), dos clients del mateix procés sumats, el so a la
  mostra amb buffers diferents, el silenci quan la font s'atura, els talls (cap sonant bé ni abans de sonar; un que
  fa tard, un tall amb les mostres del forat; aturat, cap), les entrades pròpies, una targeta (entrades i
  sortides; un pont vell no escriu al lloc d'una altra), la freqüència, la mestra, els processos que han petat, 300
  programes al llarg del temps i l'estat del servei. Ha de dir TOT CORRECTE.
- `clmxarxa prova` (amb el driver instal·lat; a Windows, l'ASIO CLM): dos programes de prova (aquest procés i una còpia seva) obren CLM amb
  buffers diferents (128 i 512) i tots dos treuen un senyal per la sortida 1 (cada un el seu, que depèn de l'hora). Amb
  CLM IN 1 ← A OUT 1 i IN 2 ← B OUT 1, tots dos han de rebre el d'A per l'1 i el de B per la 2, exactes i a la mateixa
  hora, mostra a mostra, i res per la 3. Després torna a deixar les rutes com eren. Al Mac, el terminal ha de tenir
  permís per al micròfon. Ha de dir TOT CORRECTE.
- El plugin generador d'LTC: el so (`LtcWriter`) és a les proves de `mixer_tests` (les sis freqüències a 44,1, 48 i
  96 kHz, salts, polaritat, flancs). El plugin passa `auval -v aufx Ltcg Dvsd`.
- Les proves del motor són de l'app del motor (`"Console Lab Mixer Motor" --plugin-selftest`, `--scene-test`,
  `--record-test`, `--multicard-test`, `--talls-test`, `--scan-test`, `--check-open`, `--render`, `--render-batch`,
  `--params`, `--latency-info`); les de la interfície, del control (`"Console Lab Mixer" --shot`, `--template-test`,
  `--link-test`, `--view-test`, `--front-test`), que porta un motor a dins per a les proves (sense targeta, per TCP al
  mateix Mac).
- `"Console Lab Mixer" --link-test`: un motor i dos controls (aquí mateix, per TCP): un fader, un bus i un envio d'un
  arriben al motor i a l'altre; el mateix pan des dels dos alhora (tots acaben igual); una ordre (escena nova) i
  cridar-la; els canvis sense desar; els mesuradors; el monitor de cada un (un SOLO d'A: B no el veu, el motor en fa
  dos, el so de cada un arriba només al seu control per UDP, a trossos de 128; si l'UDP no arriba a B, torna sol al
  TCP; el seu mesurador; el d'A directe a OUT 1-2 del motor, sense xarxa, i el de B encara per la xarxa, i B veu que
  aquelles sortides són del monitor d'A; i la targeta del monitor de debò, la
  sortida per defecte del Mac amb silenci: s'obre i no se li canvia la freqüència); quants controls hi ha i quan un se'n va; un control que es connecta pel nom de l'ordinador (`Nom.local`) i sap
  que el motor és aquí. Després, amb el bucle de
  missatges de l'app: un control que es connecta sol, un fader seu que arriba als altres sense fer res més, i el motor
  que cau i torna (el control s'hi torna a connectar sol).
- `"Console Lab Mixer" --view-test [carpeta]`: la finestra d'un plugin compartida per la xarxa (un motor i un control
  aquí mateix, com si el motor fos en un altre ordinador), amb l'AUPeakLimiter d'Apple: arriba la imatge (de la mida del
  contingut, amb la barra al seu lloc), un clic a l'ON l'apaga al motor i la imatge canvia, arrossegar el MIX i la roda
  el mouen, un desplegable del motor surt al control al mateix lloc i triar-ne una opció la tria al motor, i tancar-la a
  un costat la tanca a l'altre. Obre les dues finestres uns segons i mou el cursor. Amb una carpeta, hi desa el que veu
  el control (`mirall_plugin.png`).
- `open -n "Console Lab Mixer.app" --stdout fitxer --args --front-test`: amb el motor de debò, com quan el control
  l'engega: engegar-lo no el posa al davant del control, i demanar-li la seva finestra (Motor → Mostra la finestra del
  motor) sí; després el tanca. S'ha d'engegar amb `open` (des d'un terminal, l'app activa és el terminal). Si ja hi ha
  un motor obert en aquest Mac, no fa res.
- `"Console Lab Mixer Motor" --plugin-selftest`: obre plugins AU d'Apple com a inserts (so, latència, estat, enganxar-los a un
  altre canal amb els mateixos paràmetres, una escena que en torna el paràmetre, el MIX i l'ON / OFF de la finestra:
  al 0 % només el sec, alineat amb el plugin; al 50 %, la meitat de cada un; i tornar a obrir el xou desat: els plugins
  es carreguen d'un en un, com amb la pantalla de càrrega, i tornen amb l'estat del fitxer).
- `"Console Lab Mixer Motor" --scene-test`: les escenes pel camí de l'app, com si arribessin el MIDI i l'LTC: Program Change
  (i el canal), MSC GO, l'LTC (salta, torna enrere, a mà mana, SEGUEIX apagat), l'MTC, SAFE (també d'un sol paràmetre), GO / ANTERIOR,
  desfer i desar. Sense targeta ni dispositius MIDI, amb una configuració a part.
- `"Console Lab Mixer" --connect-test adreça [port]`: es connecta a un motor com el control (sense desar res) i diu si
  ho aconsegueix o per què no. Amb `open` (`open -n "Console Lab Mixer.app" --stdout fitxer --args --connect-test
  10.0.1.30`) és l'app de debò, amb el seu permís de Xarxa local; des d'un terminal, el del terminal.
- `"Console Lab Mixer" --shot carpeta`: captures de les pàgines (CANAL també sense gràfics) i dels diàlegs de targetes, de gravació i d'escenes, i
  la finestra d'un plugin amb la barra, la pantalla de càrrega (i la de sense motor, per triar-ne un altre), el de GANGS, el de reconèixer les entrades, el de processar els canals i el de les prioritats de la mescla (amb un motor a dins, sense targeta: no desa res).
- `"Console Lab Mixer Motor" --automix-test`: la MESCLA AUTO, sense targeta: tres canals (VEU, BOMBO i GTR ACÚS, pel
  nom) amb un sinus (1 kHz, 1 kHz desfasat 90° i 1,25 kHz: dins el main es distingeixen) a -29, -17 i -28,6 LUFS, un
  en silenci i una VEU 2 que només sent la banda (-40 dBFS de pic, la porta a -30); en 60 s la veu puja +2,7 i el
  bombo baixa -2,7 (cap a ±6, el marge), com a molt 0,15 dB per pas de 3 s, sense passos de desfer; dins el main, el
  camí de cada un és 0 dB (directes); el canal en silenci i la VEU 2 no es toquen; la veu, moguda a mà, s'hi queda, i
  el retoc es guarda (cantant 3 dB més fort, va cap a 3 dB per sota d'on l'han deixada); el bombo en mute, no es toca;
  apagada, ja no s'escolta. I un xou amb un bus BATERIA a -6: el BOMBO (tan fort com la VEU, però pel bus) puja 1 dB i
  la veu en baixa 1 (4 dB per sota al main); un CLICK que no va al main no es toca; el bus 3 dB avall: el bombo es
  queda on era i el canvi és un retoc. I la veu tapada: la VEU i quatre instruments (GTR 1, GTR 2, TECLAT, CAIXA, entre
  1,25 i 3 kHz) al seu lloc de la taula; la veu, uns 0,6 dB per sobre a 1-4 kHz; amb el marge a +3, passats els 30 s la
  banda baixa uns 2 dB i la veu queda entre +2 i +4 (la veu no es mou); la veu calla, la banda es queda; sense mirar-ho,
  torna on era.
- `"Console Lab Mixer Motor" --recon-test`: reconèixer què entra, pel motor i el classificador d'Apple: veu (la fa
  `say`), un charles i una guitarra acústica (Apple Loops, si hi són) i un canal en silenci; l'instrument triat a mà i
  Com ho sent; el nom del canal mana (el de la veu, anomenat BOMBO, és un bombo amb el LO CUT del bombo, i el que s'hi
  sent continua sent la veu; "?", com se sent; CH 1, el classificador); i la proposta (nom, color,
  LO CUT, EQ, TRIM i COMP de partida), i després el mateix so amb tot això aplicat: els pics, a l'entrada (després del
  TRIM) al NIVELL (-12 dBFS) i a la sortida del compressor iguals (±1,5 dB: l'estimació de l'EQ); la mescla (amb els
  faders proposats, el volum ponderat K de cada instrument respecte del que li toca: tots a ±1,5 dB); i l'AUTOAJUST
  DEL CANAL d'un canal amb la
  veu: el TRIM als 6 s (i a poc a poc: més de 10 passos en 0,7 s), la resta 6 s després i per ordre (TRIM, GATE,
  LO CUT de la veu, EQ, COMP), i al final els pics al NIVELL i iguals a la sortida; cancel·lar; i prémer-lo mentre s'hi posa (s'acaba ja; el
  paràmetre que algú ha tocat es queda com l'ha deixat). "Iguals a la sortida": bloc a bloc (0,25 s), la mediana del
  que canvia el pic de cada moment fort (el 95è percentil de la sortida no ho diu bé: els cops ràpids que el compressor
  no agafa hi sobresurten). Les regles (sense el classificador) són a `mixer_tests`.
- `"Console Lab Mixer Motor" --record-test`: grava 1 s (el main i l'entrada d'un canal) a una carpeta temporal, pel mateix camí
  que el botó GRAVA, i llegeix els WAV (canals, mostres, format, nivell).
- `"Console Lab Mixer" --template-test`: les plantilles, en una carpeta temporal: desar-ne una no toca el xou (ni el
  fitxer ni els canvis sense desar), el xou nou que en surt té les tires de la plantilla i no té fitxer, i Obre... d'una
  plantilla fa el mateix.
- `"Console Lab Mixer Motor" --multicard-test`: fa un agregat amb la primera targeta del Mac i una altra a la mateixa
  freqüència, l'obre (sense tocar la configuració), mira que hi hagi tots els canals i que soni, i el treu. També mira
  que l'ordre dels canals sigui el de la llista i no el del rellotge (la segona primer, amb la primera de rellotge), i
  les entrades i les sortides cadascuna en el seu ordre (`channelMap`, `aggregateOrder` i, de punta a punta, la sessió
  amb un agregat de debò: les sortides en un altre ordre i les entrades d'una targeta que no és a ENTRADES, fora).
  També iguala la freqüència: una targeta a una altra freqüència que la del rellotge (millor amb entrades i sortides,
  com el BlackHole) s'hi posa. En acabar, cada targeta torna a la freqüència que tenia.
  L'agregat de les proves té un altre nom (`multicard::kTestUid`): es poden passar amb l'app oberta.
- `"Console Lab Mixer Motor" --talls-test [segons] [carrega=%] [punta=%] [agregat]`: obre la targeta de la configuració (sense
  el mesclador: surt silenci) i compta els talls: els avisos del controlador i els que se senten (com el mesurador).
  `carrega`: cada bloc gasta aquest tant del buffer; `punta`: un bloc cada segon en gasta aquest altre (com en cridar
  una escena); `agregat`: si l'entrada i la sortida són targetes diferents, ho torna a provar amb un agregat de les dues
  (la de sortida, de rellotge). P. ex. `--talls-test 10 carrega=30 punta=50 agregat`. Si l'app és oberta i fa servir
  les mateixes targetes, totes dues hi treballen alhora: per a una mesura neta, tanca-la.
- `"Console Lab Mixer Motor" --scan-test [VST3|AU]`: la cerca de plugins sencera, amb una llista nova en una carpeta temporal
  (no toca la de l'app); escriu el registre i surt.
- `"Console Lab Mixer Motor" --check-open [text] [quants]`: obre els plugins de la llista de l'app que contenen el text (els
  deixa oberts, com els inserts) i diu de cada un si s'ha obert el bo, si s'ha arreglat (Waves) o si és un altre.
- `"Console Lab Mixer Motor" --render "plugin" entrada.wav sortida.wav ["Nom=valor" ...]`: fa passar un fitxer per un plugin
  de la llista de l'app, com un insert, amb els paràmetres que es diguin (el text del plugin o `n:0.5`), i en desa la
  sortida. Serveix per mesurar plugins amb senyals propis (el Smack Attack: `fxkit/dyn/wave/`). Un WAV mono el fa
  sonar com en una tira mono. `"Nom [AU]"` o `"Nom [VST3]"` tria el format (si no, el primer de la llista). Diu
  quants canals té el plugin.
- `"Console Lab Mixer Motor" --render-batch "plugin" entrada.wav feines.txt`: el mateix per a moltes sortides, amb el plugin
  obert una sola vegada. Cada línia de feines.txt és `sortida.wav<TAB>Nom=valor<TAB>...`; abans de cada una, els
  paràmetres tornen als d'en obrir-lo. Així s'ha mesurat la Pro-Q 3, també les bandes dinàmiques (`tools/proq3/`).
- `"Console Lab Mixer Motor" --params "plugin"`: la llista dels paràmetres d'un plugin (nom, valor, passos), per a --render.

## D'on ve el nucli

El projecte va sortir de **M32Emu** (Console Lab) el 23-11-2026 (commit `5e5fae0` de M32Emu, amb els canvis d'aquell dia).
Els processadors (`core/`, menys `core/mixer/`) són una **còpia** dels de M32Emu: els models de dinàmica
(`core/wingdyn/`), els efectes (`core/wingfx/`, `core/fxdsp/`), el processador de la WING (`core/WingEngine.h`),
l'EQ de la M32 i el JSON. Per portar-hi el que es calibri a M32Emu:

```
tools/actualitza_nucli.sh ../M32Emu       # copia els fitxers de tools/nucli.txt
```

i després compilar i passar les proves. `ui/Graphs.*`, `ui/WingLook.h`, `ui/M32LookAndFeel.h` i
`ui/CpuMeter.h` (amb `ui/AudioBlockLoad.h`) també vénen de M32Emu, però ja són del projecte (no les actualitza l'script).

## Estructura

```
src/MixerMain.cpp    el control (la interfície): pàgines CANALS / CANAL / E/S, diàlegs, menús, --shot, --template-test,
                     --link-test, --view-test, --front-test
src/ControlSession.h la sessió del control: la còpia del xou (Sync.h), els mesuradors i l'estat del motor, les ordres,
                     els fitxers, la connexió (i engegar el motor)
src/MotorMain.cpp    el motor (l'app Console Lab Mixer Motor): la seva finestra i les proves del motor (--plugin-selftest,
                     --scene-test, --record-test, --recon-test, --multicard-test...)
src/MotorSession.h   la sessió del motor: xou, motor, fils, targeta, plugins, MIDI i LTC, gravar, escenes, desfer,
                     escoltar (reconèixer què entra) i els AUTOAJUST
src/MotorServer.h    el motor escolta els controls: el protocol, l'estat ("t") i els mesuradors
src/MotorPanels.h    les finestres de la targeta del motor (diverses targetes; el controlador a Windows)
src/TallsLog.h       el registre de talls del motor (talls.log): els últims blocs i el que ha passat abans
src/Link.h           la connexió (TCP, el port i l'anunci a la xarxa; els mesuradors i les imatges dels plugins en binari;
                     les adreces i el nom d'aquest ordinador)
src/ScenesWindow.h   la finestra de les escenes (menú Escenes) i l'indicador ESCENA / TC de la barra
src/PluginRack.h     els plugins VST3 / AU dels inserts (obrir, estat, latència, MIX, finestres amb ON / OFF i MIX)
src/PluginView.h     la finestra d'un plugin compartida per la xarxa: el motor (capturar, comparar a trossos, JPEG)
src/PluginMirror.h   la finestra d'un plugin compartida per la xarxa: el control (la còpia, el ratolí i el teclat)
src/Natiu.h, .mm     el que demana el sistema (Mac): portar una app al davant, engegar-ne una sense que hi passi, les
                     imatges de les finestres pròpies, el ratolí i el teclat com si fossin de debò
src/PluginScan.h     la cerca de plugins (al fil principal, dient per on va)
src/PluginBrowser.h  "+ PLUGIN": la finestra per triar-ne un (cerca, fabricants, plugins, recents)
src/MultiCard.*      diverses targetes a la vegada: l'agregat de CoreAudio (Mac)
src/Escolta.h, .mm   reconèixer què entra per cada canal: el classificador de sons d'Apple (SoundAnalysis), en una cua
                     a part (què se'n fa: core/mixer/Recon.h)
src/WinAdreces.cpp   Windows: les adreces IPv4 de debò (sense les de multidifusió ni les desconnectades) i el nom (mDNS)
plugins/ltcgen/      el plugin CLM Generador LTC (VST3, AU, app autònoma)
xarxa/               la xarxa d'àudio: el driver del Mac (XarxaDriver.cpp, Info.plist; CLM i CLM Targetes), l'anell
                     (XarxaRing.h), el pont amb correcció de deriva i el filtre de l'hora (XarxaPont.h), la configuració
                     (Xarxa.h; en CFPropertyList, XarxaCF.h; en text, XarxaText.h), parlar-hi des d'una app
                     (XarxaClient.h: també els noms dels programes i les targetes), l'eina clmxarxa.cpp, el gestor
                     (gestor/: GestorMain.cpp, Matrix.h) i el servei de les targetes (servei/: ServeiMain.cpp, Info.plist;
                     a Windows, ServeiWin.cpp). Windows: la xarxa a la memòria compartida (XarxaComu.h) i win/: l'ASIO
                     CLM (XarxaAsio.cpp, .def), el sistema (XarxaWin.h, .cpp: la memòria, el mutex, l'hora, els
                     processos, el temps real) i el client (XarxaClientWin.h, .cpp)
core/mixer/          el nucli del mesclador (vegeu core/mixer/README.md): MixerModel (el xou), Sync (el xou entre el
                     motor i els controls), MixerEngine (motor),
                     TaskPool (fils), FxInsert (els efectes nostres als inserts), MixerState, ProEq (l'EQ: la Pro-Q 3),
                     Shown (els models dels menús), Scenes (les escenes), Timecode (LTC, MTC, MSC; el
                     generador d'LTC), Recon (reconèixer què entra: l'instrument, el nom, el color, el LO CUT,
                     l'EQ, el TRIM, el GATE i el COMP de partida)
core/...             el nucli copiat de M32Emu (tools/nucli.txt)
fxkit/               els efectes com a plugins (so, pantalla, finestra), compartit amb Console Lab (fxkit/README.md)
ui/                  aspecte de la WING (WingLook.h), gràfics d'EQ i de dinàmica (Graphs.*), CPU (CpuMeter.h)
tests/mixer_tests.cpp  (i proq3_refs.h, proq3_dyn_refs.h: la Pro-Q 3 mesurada, generats per tools/proq3/)
tests/xarxa_tests.cpp  la xarxa d'àudio: el driver del Mac; el pont, el filtre, el text i la xarxa de Windows
tools/               actualitza_nucli.sh i nucli.txt; instal_xarxa.sh (el driver i el servei de la xarxa; a Windows,
                     instal_xarxa.ps1); mingw-w64.cmake (compilar per a Windows des del Mac la part sense JUCE);
                     clang-cl-win.cmake (compilar-ho tot per a Windows des del Mac, amb clang-cl i xwin);
                     proq3/ (les referències de la Pro-Q 3 per a les proves de l'EQ:
                     mesura.py i referencies.py, l'estàtica; dinamica.py, les bandes dinàmiques)
resources/           la icona de l'app (icona.png; la dibuixa icona.py: python3 resources/icona.py)
```

## Pendent

DCA, enllaç de faders, temps de fos entre escenes, que Console Lab (M32Emu) faci servir fxkit
(`fxkit/PER_A_M32EMU.md`), els efectes de la M32 als inserts (ara hi ha els de la WING). La xarxa d'àudio: el mesclador dins la
xarxa (els noms de les tires als canals; que el motor hi sigui sense passar per CLM) i, si cal, més entrades a CLM.
Windows: compilar-ho i provar-ho de debò (les apps i la xarxa: l'ASIO CLM, el servei, `clmxarxa prova`).
