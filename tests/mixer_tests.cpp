// mixer_tests.cpp - Proves del nucli del Console Lab Mixer (core/mixer/): el model (xou, tires, envios sense
// bucles, sortides), el so (guanys, pan, mute, taps), els models de dinàmica, la compensació de latència, el càlcul
// en paral·lel (ha de donar el mateix que en sèrie), el canvi de pla mentre sona, les escenes i el timecode.
#include "mixer/MixerModel.h"
#include "mixer/MixerEngine.h"
#include "mixer/Shown.h"
#include "proq3_refs.h"                     // la Pro-Q 3 de veritat (tools/proq3/referencies.py)
#include "proq3_dyn_refs.h"                 // i amb bandes dinàmiques (tools/proq3/dinamica.py)
#include "mixer/FxInsert.h"
#include "mixer/Scenes.h"
#include "mixer/Sync.h"
#include "mixer/MonitorStream.h"
#include "mixer/Recon.h"
#include "mixer/AutoMix.h"
#include "../ui/AudioBlockLoad.h"      // els talls que se senten (el mesurador de CPU)
#include "../fxkit/dyn/spltd/spl_transient_designer.cpp"   // l'original del David (per comparar SplTdCircuit)
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <set>
#include <thread>

static int failures = 0;
#define CHECK(cond, ...) do { const bool ok_ = (cond); std::printf ("%s  ", ok_ ? "ok   " : "FALLA"); std::printf (__VA_ARGS__); std::printf ("\n"); if (! ok_) ++failures; } while (0)

using namespace mixer;

// El temps de CPU de tot el procés, en ms. (A Windows, std::clock és el temps de rellotge des que ha començat, no el de
// CPU: GetProcessTimes, declarada aquí per no portar <windows.h> i les seves macros.)
#ifdef _WIN32
extern "C" __declspec (dllimport) void* __stdcall GetCurrentProcess();
extern "C" __declspec (dllimport) int __stdcall GetProcessTimes (void*, void*, void*, void*, void*);
static double cpuMs()
{
    unsigned long long creation = 0, exited = 0, kernel = 0, user = 0;     // (FILETIME: unitats de 100 ns)
    GetProcessTimes (GetCurrentProcess(), &creation, &exited, &kernel, &user);
    return (double) (kernel + user) / 10000.0;
}
#else
static double cpuMs() { return 1000.0 * (double) std::clock() / CLOCKS_PER_SEC; }
#endif

// Una targeta de prova: NI entrades i NO sortides de N mostres
struct Card
{
    int N, NI, NO;
    std::vector<std::vector<float>> in, out;
    std::vector<const float*> ip; std::vector<float*> op;
    Card (int n, int ni, int no) : N (n), NI (ni), NO (no), in ((size_t) ni, std::vector<float> ((size_t) n, 0.0f)), out ((size_t) no, std::vector<float> ((size_t) n, 0.0f))
    {
        for (auto& v : in) ip.push_back (v.data());
        for (auto& v : out) op.push_back (v.data());
    }
    void run (Engine& e, int blocks = 1) { for (int b = 0; b < blocks; ++b) e.process (ip.data(), NI, op.data(), NO, N); }
};
// Els ids amb els mains primer i després la resta (l'escena els té per grups: canals, busos, mains, matrius)
static std::vector<int> mainFirst (const Model& m)
{
    std::vector<int> v;
    for (int id : m.stripIds()) if (m.kind (id) == Kind::Main) v.push_back (id);
    for (int id : m.stripIds()) if (m.kind (id) != Kind::Main) v.push_back (id);
    return v;
}
static std::pair<int, int> P (int a, int b) { return { a, b }; }
static bool near (double a, double b, double tol) { return std::abs (a - b) <= tol; }
static double db (double x) { return 20.0 * std::log10 (std::max (1e-12, std::abs (x))); }

// Un insert de prova: retarda (latència declarada) i multiplica
struct FakeInsert : InsertProcessor
{
    int lat; float gain; std::vector<float> bl, br; int pos = 0;
    FakeInsert (int l, float g) : lat (l), gain (g), bl ((size_t) std::max (1, l), 0.0f), br ((size_t) std::max (1, l), 0.0f) {}
    void process (float* L, float* R, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            if (lat > 0) { const float x = L[i]; L[i] = bl[(size_t) pos] * gain; bl[(size_t) pos] = x;
                           if (R) { const float y = R[i]; R[i] = br[(size_t) pos] * gain; br[(size_t) pos] = y; } pos = (pos + 1) % lat; }
            else { L[i] *= gain; if (R) R[i] *= gain; }
        }
    }
    int latency() const override { return lat; }
};



int main()
{
    std::printf ("--- Model: escena nova, tires, envios ---\n");
    {
        Model m;
        const auto ids = mainFirst (m);
        int mains = 0, chans = 0;
        for (int id : ids) { if (m.kind (id) == Kind::Main) ++mains; if (m.kind (id) == Kind::Channel) ++chans; }
        const int main = ids[0], ch1 = ids[1], ch8 = ids[8];
        CHECK (mains == 1 && chans == 8 && m.getNum (ch1, "in/l", -9) == 0 && m.getNum (ch8, "in/l", -9) == 7 && m.sendIndex (ch1, main) == 0,
               "escena nova: 1 main i 8 canals (entrades 1-8), cada canal al main");
        CHECK (m.outs().size() == 2 && m.outs()[0].strip == main && m.outs()[1].side == 1, "el main surt per les sortides 1-2");
        CHECK (m.getText (ch1, "gate/mdl") == "GATE" && m.getText (ch1, "dyn/mdl") == "COMP" && m.has (ch1, "dyn/thr") && m.getFlag (ch1, "eq/on") && m.eqBandCount (ch1) == 0,
               "cada tira porta GATE, EQ (sense bandes, com la Pro-Q) i COMP amb els valors per defecte");
        const int bus = m.addStrip (Kind::Bus, true), mtx = m.addStrip (Kind::Matrix, true);
        CHECK (m.name (bus) == "BUS 1" && m.sendIndex (bus, main) == 0 && m.sendTargets (mtx).empty(), "un bus nou va al main; una matriu nova no envia enlloc");
        CHECK (m.addSend (ch1, bus) && m.addSend (main, mtx), "canal -> bus; main -> matriu");
        CHECK (! m.canSend (main, ch1) && ! m.canSend (mtx, ch1) && ! m.canSend (bus, bus) && ! m.canSend (ch1, bus),
               "sense bucles: el main no pot enviar al canal, la matriu tampoc (main -> mtx), ni a si mateix, ni dues vegades");
        CHECK (m.canSend (bus, mtx) && m.addSend (bus, mtx) && ! m.canSend (mtx, bus), "graf lliure: un bus a la matriu (i llavors la matriu no pot tornar al bus)");
        const int ch9 = m.addStrip (Kind::Channel, true);
        CHECK (m.getNum (ch9, "in/l", -9) == 8 && m.getNum (ch9, "in/r", -9) == 9, "un canal estèreo nou agafa les entrades lliures 9-10");
        m.removeStrip (bus);
        CHECK (m.sendIndex (ch1, bus) < 0 && m.strip (bus) == nullptr, "esborrar un bus treu els envios que hi anaven");
        m.setDynModel (ch1, "dyn", "LA2A-C");
        CHECK (m.getText (ch1, "dyn/mdl") == "LA2A-C" && m.has (ch1, "dyn/peak") && ! m.has (ch1, "dyn/thr"), "COMP -> LA-2A (circuit): les seves claus");
        // copiar i enganxar una secció (GATE, EQ, COMP) a una altra tira
        {
            Model o; o.newScene (2);
            const auto v = mainFirst (o);
            const int a = v[1], b = v[2], bus = o.addStrip (Kind::Bus, true);
            o.setDynModel (a, "dyn", "LA2A-C"); o.setFlag (a, "dyn/on", true); o.setNum (a, "dyn/peak", 63);
            o.addEqBand (a, mixer::pq::Bell, 2000, 0, 1); o.addEqBand (a, mixer::pq::Bell, 3000, 0, 1); o.addEqBand (a, mixer::pq::Bell, 4000, 0, 1);
            o.setNum (a, "eq/bands/2/g", 4.5); o.setFlag (a, "gate/on", true); o.setNum (a, "gate/thr", -33);
            for (const char* k : { "gate", "eq", "dyn" }) { CHECK (o.pasteSection (b, k, o.copySection (a, k)) && o.pasteSection (bus, k, o.copySection (a, k)), "enganxar %s", k); }
            CHECK (o.getText (b, "dyn/mdl") == "LA2A-C" && o.getFlag (b, "dyn/on") && o.getNum (b, "dyn/peak", 0) == 63 && o.getNum (bus, "eq/bands/2/g", 0) == 4.5
                   && o.getFlag (bus, "gate/on") && o.getNum (bus, "gate/thr", 0) == -33 && o.state().strips[(size_t) o.indexOf (b)].dyn.emulated,
                   "copiar GATE, EQ i COMP d'un canal a un altre canal i a un bus: el model, l'ON i els valors");
            wing::JValue bad; bad.type = wing::JValue::Object; bad.make ("mdl")->setString ("NO-HI-ES");
            CHECK (! o.pasteSection (b, "dyn", bad) && ! o.pasteSection (b, "eq", bad) && ! o.pasteSection (b, "fdr", o.copySection (a, "dyn"))
                   && o.getText (b, "dyn/mdl") == "LA2A-C", "no enganxa el que no és una secció vàlida (i no toca res)");
        }
        // copiar una tira sencera i enganxar-ne els mòduls triats (inserts amb els paràmetres, enviaments...)
        {
            Model o; o.newScene (3);
            const auto v = mainFirst (o);
            const int a = v[1], b = v[2], c = v[3], bus = o.addStrip (Kind::Bus, true);
            o.setNum (a, "trim", 6); o.setFlag (a, "lc/on", true); o.setNum (a, "lc/f", 120);
            o.addEqBand (a, mixer::pq::LowShelf, 100, 0, 1); o.addEqBand (a, mixer::pq::Bell, 500, 0, 1);
            o.setFlag (a, "gate/on", true); o.setNum (a, "eq/bands/1/g", -3); o.setDynModel (a, "dyn", "LA2A-C");
            o.addFxInsert (a, "fx-a", "ST-DL"); o.setNum (a, "ins/0/fxmix", 40);
            o.addInsert (a, { { "uid", "pl-a" }, { "type", "plugin" }, { "name", "Un plugin" }, { "state", "QUJD" } });
            o.addSend (a, bus, -7.0f);
            o.setNum (a, "fdr", -5); o.setNum (a, "pan", 30); o.setText (a, "name", "Veu");
            o.addFxInsert (b, "fx-b", "HALL");
            int n = 0;
            auto uid = [&n] { return "nou-" + std::to_string (++n); };
            const wing::JValue src = o.copyStrip (a);
            CHECK (o.pasteStrip (b, src, Model::ModAll, uid) == 11, "enganxar-ho tot: els 11 mòduls");
            CHECK (o.getNum (b, "trim", 0) == 6 && o.getFlag (b, "lc/on") && o.getNum (b, "lc/f", 0) == 120 && o.getFlag (b, "gate/on")
                   && o.getNum (b, "eq/bands/1/g", 0) == -3 && o.getText (b, "dyn/mdl") == "LA2A-C" && o.getNum (b, "fdr", 0) == -5
                   && o.getNum (b, "pan", 0) == 30 && o.name (b) == "Veu" && o.getNum (b, "in/l", -1) == 1,
                   "tot: entrada, GATE, EQ, COMP, fader, pan i nom (l'entrada física es queda)");
            CHECK (o.insertCount (b) == 2 && o.getText (b, "ins/0/mdl") == "ST-DL" && o.getNum (b, "ins/0/fxmix", 0) == 40
                   && o.getText (b, "ins/1/state") == "QUJD" && o.getText (b, "ins/0/uid") == "nou-1" && o.getText (b, "ins/1/uid") == "nou-2"
                   && o.getText (a, "ins/0/uid") == "fx-a",
                   "inserts: substitueixen els de la tira (el HALL ja no hi és), amb els paràmetres i l'estat del plugin, i uids nous");
            CHECK (o.sendIndex (b, bus) >= 0 && o.getNum (b, o.sendPath (b, bus) + "/lvl", 0) == -7 && o.sendIndex (b, v[0]) >= 0,
                   "enviaments: els de la tira copiada");
            // només uns quants mòduls; la resta no es toca
            o.setNum (c, "fdr", -20);
            CHECK (o.pasteStrip (c, src, Model::ModEq | Model::ModInserts, uid) == 2 && o.getNum (c, "eq/bands/1/g", 0) == -3
                   && o.insertCount (c) == 2 && o.getNum (c, "fdr", 0) == -20 && o.getText (c, "dyn/mdl") == "COMP" && ! o.getFlag (c, "gate/on")
                   && o.name (c) != "Veu" && o.sendIndex (c, bus) < 0, "només EQ i INSERTS: la resta de la tira es queda");
            // els enviaments que farien un bucle, no (el bus enganxat d'un canal que hi envia)
            CHECK (o.pasteStrip (bus, src, Model::ModSends, uid) == 1 && o.sendIndex (bus, bus) < 0 && o.sendIndex (bus, v[0]) >= 0,
                   "enviaments a un bus: el que aniria a si mateix no s'enganxa");
            CHECK (o.pasteStrip (999, src, Model::ModAll, uid) == 0 && o.pasteStrip (c, wing::JValue(), Model::ModAll, uid) == 0,
                   "no enganxa a una tira que no hi és, ni el que no és una tira");
            CHECK (o.state().strips[(size_t) o.indexOf (b)].dyn.emulated, "la tira enganxada fa un estat bo");
        }
        // l'ordre: per grups (canals, busos, mains, matrius); dins del grup, el que triï l'usuari
        {
            Model o; o.newScene (3);
            const auto v = mainFirst (o);                                // main1, ch1, ch2, ch3
            const int bus = o.addStrip (Kind::Bus, true), mtx = o.addStrip (Kind::Matrix, true), main2 = o.addStrip (Kind::Main, true);
            const int ch4 = o.addStrip (Kind::Channel, false);
            CHECK (o.stripIds() == std::vector<int> ({ v[1], v[2], v[3], ch4, bus, v[0], main2, mtx }),
                   "les tires van per grups: canals, busos, mains, matrius (un canal nou va al final dels canals)");
            o.moveStrip (v[3], 0);                                       // ch3 al principi
            o.moveStrip (v[1], 99);                                      // ch1 al final... dels canals
            o.moveStrip (main2, 0);                                      // main2 al principi... dels mains
            const auto w = o.stripIds();
            Model o2; o2.load (o.save());
            CHECK (w == std::vector<int> ({ v[3], v[2], ch4, v[1], bus, main2, v[0], mtx }) && o2.stripIds() == w && o.sendIndex (v[1], v[0]) == 0,
                   "canviar l'ordre: només dins del grup; es desa a l'escena i els envios no canvien");
            Model o3;
            o3.load ("{\"type\":\"consolelab.mixer\",\"strips\":[{\"id\":1,\"kind\":\"main\"},{\"id\":2,\"kind\":\"mtx\"},{\"id\":3,\"kind\":\"ch\"},"
                     "{\"id\":4,\"kind\":\"bus\"},{\"id\":5,\"kind\":\"ch\"}],\"outs\":[]}");
            CHECK (o3.stripIds() == std::vector<int> ({ 3, 5, 4, 1, 2 }), "una escena amb un altre ordre s'obre per grups");
        }
        // CANALS -> TOTS: un ordre lliure (canals i busos barrejats), a part del del model
        {
            Model o; o.newScene (3);
            const auto v = mainFirst (o);                                // main, ch1, ch2, ch3
            const int bus = o.addStrip (Kind::Bus, true);
            const auto groups = o.stripIds();                            // ch1 ch2 ch3 bus main
            CHECK (! o.hasAllOrder() && o.allOrder() == groups, "sense ordre lliure, TOTS és l'ordre per grups");
            CHECK (o.moveInAll (bus, 1), "moure un bus entre dos canals a TOTS");
            CHECK (o.allOrder() == std::vector<int> ({ v[1], bus, v[2], v[3], v[0] }) && o.stripIds() == groups,
                   "TOTS: ch1, bus, ch2, ch3, main; l'ordre del model continua per grups");
            o.moveInAll (v[0], 0);
            const int ch4 = o.addStrip (Kind::Channel, false);
            CHECK (o.allOrder() == std::vector<int> ({ v[0], v[1], bus, v[2], v[3], ch4 }), "un canal nou va després de l'últim canal de TOTS");
            o.removeStrip (v[2]);
            CHECK (o.allOrder() == std::vector<int> ({ v[0], v[1], bus, v[3], ch4 }), "esborrar una tira la treu de TOTS");
            Model o2;
            CHECK (o2.load (o.save()) && o2.allOrder() == o.allOrder(), "l'ordre de TOTS es desa amb l'escena");
            o.clearAllOrder();
            CHECK (! o.hasAllOrder() && o.allOrder() == o.stripIds(), "PER GRUPS: TOTS torna a l'ordre del model");
            // el color d'una tira
            CHECK (o.colour (v[1]).empty(), "una tira nova no té color");
            o.setColour (v[1], "E0412B");
            CHECK (o.colour (v[1]) == "E0412B", "posar color a una tira");
            Model o4;
            o4.load ("{\"type\":\"consolelab.mixer\",\"strips\":[{\"id\":1,\"kind\":\"ch\",\"color\":2}],\"outs\":[]}");
            CHECK (o4.colour (1).empty(), "les escenes d'abans (color amb un número): sense color");
            // FORT: es desa, s'enganxa amb el nom i no reconfigura la tira
            const std::string sigBefore = o.state().strips[(size_t) o.indexOf (v[1])].sig;
            const bool was = o.colourStrong (v[1]);
            o.setColourStrong (v[1], true);
            Model o5;
            o5.load (o.save());
            o5.pasteStrip (v[3], o5.copyStrip (v[1]), Model::ModName, [] { return std::string ("u"); });
            CHECK (! was && o5.colourStrong (v[1]) && o5.colourStrong (v[3]) && o5.colour (v[3]) == "E0412B"
                       && o.state().strips[(size_t) o.indexOf (v[1])].sig == sigBefore,
                   "FORT (colorStrong): per defecte no; es desa, s'enganxa amb el nom i el color, i no reconfigura la tira");
        }
        // desfer: una foto de l'escena i tornar-hi (els solos es queden)
        {
            Model o; o.newScene (2);
            const auto v = mainFirst (o);
            const std::string before = o.snapshot();
            o.setSolo (v[1], true);
            o.setNum (v[1], "fdr", -20); o.addStrip (Kind::Bus, true);
            CHECK (o.restore (before) && o.getNum (v[1], "fdr", 99) == 0 && o.stripIds().size() == 3 && o.solo (v[1]) && o.snapshot() == before,
                   "desfer: tornar a la foto d'abans (fader, tira nova) sense perdre el solo");
        }
        // desar i tornar a obrir
        const std::string a = m.save();
        Model m2;
        CHECK (m2.load (a) && m2.save() == a && m2.stripIds() == m.stripIds(), "desar i tornar a obrir l'escena dona el mateix (%d bytes)", (int) a.size());
        const int nx = m2.addStrip (Kind::Channel, false);
        CHECK (nx > *std::max_element (ids.begin(), ids.end()) && m2.indexOf (nx) >= 0, "els ids nous no es repeteixen després d'obrir una escena");
        Model m3;
        CHECK (! m3.load ("{\"type\":\"snapshot.11\",\"ae_data\":{}}"), "una memòria de la WING no és una escena del mesclador");
    }

    std::printf ("--- So: guany, pan, mute, fader, taps ---\n");
    {
        Model m;
        Engine e; e.prepare (48000);
        Card c (512, 16, 16);
        for (int i = 0; i < c.N; ++i) c.in[0][(size_t) i] = 0.5f;
        const auto ids = mainFirst (m);
        const int main = ids[0], ch1 = ids[1];
        e.publish (m.state()); c.run (e, 2);
        CHECK (near (c.out[0].back(), 0.5 * 0.70710678, 1e-4) && near (c.out[1].back(), 0.5 * 0.70710678, 1e-4),
               "canal 1 a 0 dB al main, pan al centre: -3 dB a cada costat (%.4f %.4f)", c.out[0].back(), c.out[1].back());
        m.setNum (ch1, "pan", -100); e.publish (m.state()); c.run (e, 2);
        CHECK (near (c.out[0].back(), 0.5, 1e-4) && near (c.out[1].back(), 0.0, 1e-4), "pan a l'esquerra (%.4f %.4f)", c.out[0].back(), c.out[1].back());
        m.setNum (ch1, "pan", 0); m.setNum (ch1, "fdr", -6.0206); e.publish (m.state()); c.run (e, 2);
        CHECK (near (c.out[0].back(), 0.25 * 0.70710678, 1e-4), "fader a -6 dB (%.4f)", c.out[0].back());
        m.setNum (ch1, "fdr", 0); m.setNum (ch1, "trim", 6.0206); e.publish (m.state()); c.run (e, 2);
        CHECK (near (c.out[0].back(), 0.70710678, 1e-3), "guany d'entrada +6 dB (%.4f)", c.out[0].back());
        m.setNum (ch1, "trim", 0); m.setFlag (ch1, "mute", true); e.publish (m.state()); c.run (e, 2);
        CHECK (std::abs (c.out[0].back()) < 1e-6, "mute");
        m.setFlag (ch1, "mute", false); m.setNum (main, "fdr", -144); e.publish (m.state()); c.run (e, 2);
        CHECK (std::abs (c.out[0].back()) < 1e-6, "el fader del main a baix");
        m.setNum (main, "fdr", 0);
        // sortida directa del canal 1 (abans del fader) per la sortida 3, amb el fader del canal a baix
        m.setNum (ch1, "fdr", -144);
        m.setOut (2, ch1, TapPre, 0);
        e.publish (m.state()); c.run (e, 2);
        CHECK (near (c.out[2].back(), 0.5, 1e-4) && std::abs (c.out[0].back()) < 1e-6, "sortida directa pre-fader (%.4f), amb el fader a baix", c.out[2].back());
        // envio pre-fader a un bus: hi arriba encara que el fader del canal sigui a baix
        const int bus = m.addStrip (Kind::Bus, false);
        m.addSend (ch1, bus, 0.0f, TapPre);
        m.setText (bus, "mode", "pre");                            // (el mode del bus mana: un bus nou és POST)
        m.setOut (3, bus, TapPost, 0);
        e.publish (m.state()); c.run (e, 2);
        CHECK (near (c.out[3].back(), 0.5 * 0.70710678, 1e-4), "envio pre-fader a un bus mono (%.4f)", c.out[3].back());
        // estèreo: entrades 1 i 2 en un canal estèreo
        Model s; s.newScene (0);
        const int sc = s.addStrip (Kind::Channel, true);
        for (int i = 0; i < c.N; ++i) c.in[1][(size_t) i] = 0.25f;
        Engine e2; e2.prepare (48000); e2.publish (s.state()); c.run (e2, 2);
        CHECK (near (c.out[0].back(), 0.5, 1e-4) && near (c.out[1].back(), 0.25, 1e-4) && s.getNum (sc, "in/r") == 1,
               "canal estèreo (entrades 1-2) al main: L i R per separat (%.4f %.4f)", c.out[0].back(), c.out[1].back());
    }

    std::printf ("--- Busos: PRE, POST o SUBGRUP (el mode del bus mana sobre tots els envios) ---\n");
    {
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int main = ids[0], ch1 = ids[1], ch2 = ids[2];
        const int bus = m.addStrip (Kind::Bus, true);                  // (el bus va al main)
        CHECK (m.getText (bus, "mode") == "post" && m.busMode (bus) == TapPost, "un bus nou: POST");
        m.removeSend (ch1, main); m.removeSend (ch2, main);            // els canals només arriben al main pel bus
        m.addSend (ch1, bus, -20.0f, TapPre); m.addSend (ch2, bus, -20.0f, TapPost);    // (cada envio amb una presa diferent)
        m.setNum (ch1, m.sendPath (ch1, bus) + "/pan", 50);
        m.setNum (ch1, "fdr", -6.0206); m.setNum (ch1, "pan", -100);
        m.setNum (ch2, "fdr", -144);
        Engine e; e.prepare (48000);
        Card c (512, 2, 2);
        for (int i = 0; i < c.N; ++i) { c.in[0][(size_t) i] = 0.5f; c.in[1][(size_t) i] = 0.3f; }
        auto run = [&] { e.publish (m.state()); c.run (e, 3); };
        float gl, gr, ml, mr;
        // SUBGRUP: tots dos post-fader a 0 dB i sense pan propi (el canal 2 té el fader a baix: no hi arriba)
        m.setText (bus, "mode", "sub"); run();
        const auto st = m.state();
        const auto& s1 = st.strips[(size_t) m.indexOf (ch1)].sends[0];
        CHECK (s1.tap == TapPost && s1.lvl == 0.0f && s1.pan == 0.0f && m.getNum (ch1, m.sendPath (ch1, bus) + "/lvl", 0) == -20.0,
               "SUBGRUP: post a 0 dB i sense pan propi (el nivell de l'envio es guarda, però no hi compta)");
        CHECK (near (c.out[0].back(), 0.25, 1e-4) && std::abs (c.out[1].back()) < 1e-6,
               "SUBGRUP: manen el fader (-6 dB) i el pan (esquerra) del canal; el canal amb el fader a baix no hi arriba (%.4f %.4f)", c.out[0].back(), c.out[1].back());
        // PRE: tots dos pre-fader, amb el nivell (-20 dB) i el pan de cada envio
        m.setText (bus, "mode", "pre"); run();
        wing::Engine::monoPan (50.0f, gl, gr); wing::Engine::monoPan (0.0f, ml, mr);
        CHECK (near (c.out[0].back(), 0.1 * (0.5 * gl + 0.3 * ml), 1e-5), "PRE: tots els envios abans del fader, amb el seu nivell i pan, encara que l'envio digués POST (%.4f)", c.out[0].back());
        // POST: tots dos post-fader
        m.setText (bus, "mode", "post"); run();
        wing::Engine::balance (50.0f, gl, gr);
        CHECK (near (c.out[0].back(), 0.1 * 0.25 * gl, 1e-5), "POST: tots els envios després del fader, encara que l'envio digués PRE (%.4f)", c.out[0].back());
        // escenes d'abans (sense "mode"): el que feien els envios
        Model o;
        o.load ("{\"type\":\"consolelab.mixer\",\"strips\":[{\"id\":1,\"kind\":\"ch\",\"sends\":[{\"to\":3,\"tap\":\"pre\"},{\"to\":4,\"tap\":\"sub\"},{\"to\":5,\"tap\":\"pre\"}]},"
                "{\"id\":2,\"kind\":\"ch\",\"sends\":[{\"to\":3,\"tap\":\"pre\"},{\"to\":5,\"tap\":\"post\"}]},"
                "{\"id\":3,\"kind\":\"bus\"},{\"id\":4,\"kind\":\"bus\"},{\"id\":5,\"kind\":\"bus\"},{\"id\":6,\"kind\":\"bus\"}],\"outs\":[]}");
        CHECK (o.getText (3, "mode") == "pre" && o.getText (4, "mode") == "sub" && o.getText (5, "mode") == "post" && o.getText (6, "mode") == "post",
               "una escena d'abans: el mode de cada bus surt dels envios que hi arribaven (tots PRE, algun SUB, barrejats, cap)");
    }

    std::printf ("--- Dinàmica als llocs GATE / COMP ---\n");
    {
        Model m; m.newScene (1);
        const int ch = mainFirst (m)[1];
        Engine e; e.prepare (48000);
        Card c (480, 2, 2);
        auto level = [&]
        {
            e.publish (m.state());
            double sq = 0; int n = 0;
            for (int b = 0; b < 100; ++b)
            {
                for (int i = 0; i < c.N; ++i) c.in[0][(size_t) i] = 0.5f * (float) std::sin (2 * M_PI * 1000.0 * (b * c.N + i) / 48000.0);
                c.run (e);
                if (b >= 80) for (float v : c.out[0]) { sq += (double) v * v; ++n; }
            }
            return 10 * std::log10 (sq / n);
        };
        const double ref = level();
        m.setFlag (ch, "dyn/on", true); m.setNum (ch, "dyn/thr", -30); m.setNum (ch, "dyn/ratio", 4);
        const double comp = level();
        CHECK (comp < ref - 6.0, "WING Compressor al COMP: comprimeix (%.1f -> %.1f dB)", ref, comp);
        m.setDynModel (ch, "dyn", "LA2A-C"); m.setNum (ch, "dyn/peak", 70);
        const double la = level();
        CHECK (la < ref - 3.0 && e.meters (ch) && e.meters (ch)->dynGr.load() > 1.0f, "LA-2A (circuit) al COMP: comprimeix (%.1f dB, GR %.1f)", la, e.meters (ch)->dynGr.load());
        m.setFlag (ch, "dyn/on", false); m.setFlag (ch, "gate/on", true); m.setNum (ch, "gate/thr", 0); m.setNum (ch, "gate/range", 60); m.setText (ch, "gate/ratio", "GATE");
        const double g = level();
        CHECK (g < ref - 20.0, "WING Gate al GATE, llindar per sobre del senyal: tanca (%.1f dB)", g);
        // la barra del GATE: la reducció d'ara (no el màxim del bloc), perquè segueixi l'atac de la porta
        auto gateMeter = [&] (double attMs, std::vector<float>& after)
        {
            m.setNum (ch, "gate/thr", -40); m.setNum (ch, "gate/att", attMs); m.setNum (ch, "gate/hld", 0); m.setNum (ch, "gate/rel", 50);
            e.publish (m.state());
            for (auto& v : c.in[0]) v = 0.0f;
            for (int b = 0; b < 100; ++b) c.run (e);                      // 1 s de silenci: tancada
            after = { e.meters (ch)->gateGr.load() };
            for (int b = 0; b < 4; ++b)                                    // 4 blocs de 10 ms de senyal
            {
                for (int i = 0; i < c.N; ++i) c.in[0][(size_t) i] = 0.5f * (float) std::sin (2 * M_PI * 1000.0 * (b * c.N + i) / 48000.0);
                c.run (e);
                after.push_back (e.meters (ch)->gateGr.load());
            }
        };
        std::vector<float> g0, g10;
        gateMeter (0.0, g0);
        CHECK (g0[0] > 59.0f && g0[1] < 0.1f && g0[2] < 0.1f,
               "barra del GATE, atac 0 ms: tancada %.1f dB; 10 ms després d'arribar el senyal, %.2f dB (oberta)", g0[0], g0[1]);
        gateMeter (10.0, g10);
        // (la porta fa l'atac en dB amb una constant de temps de 10 ms: 60 · e^-1 = 22 dB als 10 ms, 8 dB als 20 ms)
        CHECK (g10[0] > 59.0f && g10[1] > 15.0f && g10[1] < 30.0f && g10[2] > 4.0f && g10[2] < 12.0f && g10[4] < 2.0f,
               "barra del GATE, atac 10 ms: %.1f / %.1f / %.1f / %.1f dB als 10 / 20 / 30 / 40 ms (segueix la porta)", g10[1], g10[2], g10[3], g10[4]);
        m.setFlag (ch, "gate/on", false); e.publish (m.state()); c.run (e);
        CHECK (e.meters (ch)->gateGr.load() == 0.0f, "GATE apagat: la barra a zero");
        // L'ATTACK, com diu el manual de la WING: el temps que tarda a recuperar uns dos terços de la reducció (una
        // constant de temps: al cap de l'ATTACK, queda la reducció · e^-1). Esglaó de silenci a -10 dBFS.
        for (const char* mdl : { "GATE", "EXP" })
            for (double att : { 1.0, 10.0, 50.0, 100.0 })
            {
                Model g; g.newScene (1);
                const int gc = mainFirst (g)[1];
                g.setDynModel (gc, "gate", mdl); g.setFlag (gc, "gate/on", true);
                g.setNum (gc, "gate/thr", -40); g.setNum (gc, "gate/att", att);
                const auto& cfg = g.state().strips[(size_t) g.indexOf (gc)].gate.cfg;
                wing::Engine::NativeChain nc; nc.configure (cfg, 48000.0);
                std::vector<float> x (48000 * 4, 0.0f);
                const int on = 48000 * 3;                                  // 3 s de silenci: tancada del tot
                for (size_t i = (size_t) on; i < x.size(); ++i) x[i] = 0.316f;
                for (size_t i = 0; i < x.size(); i += 64) nc.process (x.data() + i, nullptr, 64);
                const double closed = -20.0 * std::log10 (std::max (1e-9f, x[(size_t) on] / 0.316f));
                double t = -1;
                for (int i = on; i < (int) x.size(); ++i)
                    if (-20.0 * std::log10 (x[(size_t) i] / 0.316f) <= closed * std::exp (-1.0)) { t = 1000.0 * (i - on) / 48000.0; break; }
                CHECK (std::abs (t - att) < 0.05 * att + 0.05, "%s ATTACK %.0f ms: recupera dos terços (de %.0f dB a %.1f dB) en %.2f ms",
                       mdl, att, closed, closed * std::exp (-1.0), t);
            }
    }

    std::printf ("--- Gravar: unes preses de tires, alineades entre elles ---\n");
    {
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const auto def = m.recSources();
        m.setRecSources ({ { ids[1], TapInput }, { ids[2], TapPre }, { ids[0], TapPost } });
        Model r; r.load (m.save());
        r.removeStrip (ids[2]);
        const auto v = r.recSources();
        CHECK (def.size() == 1 && def[0].strip == ids[0] && def[0].tap == TapPost && v.size() == 2 && v[0].strip == ids[1] && v[0].tap == TapInput && v[1].strip == ids[0],
               "les fonts són de l'escena (per defecte, el main post-fader); es desen; una tira esborrada ja no hi és");
    }
    {
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int mainId = ids[0], ch1 = ids[1], ch2 = ids[2];
        auto& ins = *Model::node (m.strip (ch1), "ins");
        wing::JValue slot; slot.type = wing::JValue::Object; slot.make ("type")->setString ("test");
        ins.items.push_back (slot);
        auto fake = std::make_shared<FakeInsert> (100, 1.0f);       // (el canal 1 arriba 100 mostres tard)
        InsertResolver res = [&] (int id, int k, const wing::JValue&) -> std::shared_ptr<InsertProcessor> { return id == ch1 && k == 0 ? fake : nullptr; };
        struct Sink : Engine::RecordSink
        {
            std::vector<float> L[4], R[4];
            int monoBlocks[4] {};
            void record (int k, const float* l, const float* r, int n) override
            {
                L[k].insert (L[k].end(), l, l + n);
                if (r != nullptr) R[k].insert (R[k].end(), r, r + n); else ++monoBlocks[k];
            }
        } sink;
        Engine e; e.prepare (48000);
        e.setRecord ({ { mainId, TapPost }, { ch1, TapPre }, { ch2, TapInput }, { 999, TapPost } });   // (999: no hi és)
        e.publish (m.state (res));
        Card c (256, 2, 2);
        c.run (e);                                                 // (una tira nova entra amb una rampa curta)
        e.setRecordSink (&sink);
        c.in[0][10] = 1.0f; c.in[1][10] = 1.0f;
        for (int b = 0; b < 3; ++b) { c.run (e); c.in[0][10] = c.in[1][10] = 0.0f; }
        e.setRecordSink (nullptr);
        c.run (e);
        auto peakAt = [] (const std::vector<float>& x) { int k = 0; for (int i = 0; i < (int) x.size(); ++i) if (std::abs (x[(size_t) i]) > std::abs (x[(size_t) k])) k = i; return k; };
        const int pm = peakAt (sink.L[0]), p1 = peakAt (sink.L[1]), p2 = peakAt (sink.L[2]);
        CHECK (sink.L[0].size() == 768 && sink.R[0].size() == 768 && sink.monoBlocks[2] == 3 && sink.R[2].empty() && sink.L[3].empty() && e.recordMono (2) && ! e.recordMono (0),
               "el sink rep les fonts (768 mostres en 3 blocs; l'entrada d'un canal mono, en mono; una tira que no hi és, res); setRecordSink (nullptr) para");
        CHECK (pm == p1 && p1 == p2 && pm >= 110 && std::abs (sink.L[2][(size_t) p2] - 1.0f) < 1e-6,
               "alineades: l'impuls surt a la mateixa mostra al main, al PRE del canal 1 (+100 de latència) i a l'entrada del canal 2 (%d, %d, %d)", pm, p1, p2);
        // engegar i parar mentre sona (un altre fil): quan setRecordSink torna, el sink vell ja no rep res
        {
            struct Owned : Engine::RecordSink
            {
                std::atomic<bool> alive { true };
                std::atomic<int> late { 0 }, got { 0 };
                void record (int, const float*, const float*, int) override { if (! alive.load()) ++late; ++got; }
            };
            std::atomic<bool> run { true };
            std::thread audio ([&] { Card cc (256, 2, 2); while (run.load()) cc.run (e); });
            int late = 0, got = 0;
            for (int k = 0; k < 300; ++k)
            {
                auto o = std::make_unique<Owned>();
                e.setRecordSink (o.get());
                std::this_thread::sleep_for (std::chrono::microseconds (200));
                e.setRecordSink (nullptr);
                o->alive = false;                              // (des d'ara, rebre res seria un error)
                std::this_thread::sleep_for (std::chrono::microseconds (50));
                late += o->late.load(); got += o->got.load();
            }
            run = false; audio.join();
            CHECK (late == 0 && got > 0, "300 vegades engegar i parar mentre sona: el sink vell no rep res després de setRecordSink (%d trossos rebuts)", got);
        }
    }

    {
        // Un insert posat mentre sona (100 mostres de latència, gira la fase i baixa 6 dB): acabat el fos, només en surt
        // el processat. Un impuls: abans, a p0; després, a p0 + 100 i a -0,5; a p0 no hi ha d'haver res (el sec)
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int ch1 = ids[1];
        std::shared_ptr<FakeInsert> fake;
        InsertResolver res = [&] (int id, int k, const wing::JValue&) -> std::shared_ptr<InsertProcessor> { return id == ch1 && k == 0 ? fake : nullptr; };
        Engine e; e.prepare (48000);
        Card c (256, 2, 2);
        e.publish (m.state (res));
        auto impulse = [&]
        {
            for (int b = 0; b < 8; ++b) c.run (e);                      // (que acabin les rampes i els fosos)
            c.in[0][10] = 1.0f;
            std::vector<float> L;
            for (int b = 0; b < 2; ++b) { c.run (e); L.insert (L.end(), c.out[0].begin(), c.out[0].end()); c.in[0][10] = 0.0f; }
            return L;
        };
        const auto before = impulse();
        int p0 = 0;
        for (int i = 0; i < (int) before.size(); ++i) if (std::abs (before[(size_t) i]) > std::abs (before[(size_t) p0])) p0 = i;
        fake = std::make_shared<FakeInsert> (100, -0.5f);
        m.addInsert (ch1, { { "type", "test" } });
        e.publish (m.state (res));
        const auto after = impulse();
        float rest = 0.0f;
        for (int i = 0; i < (int) after.size(); ++i) if (i != p0 + 100) rest = std::max (rest, std::abs (after[(size_t) i]));
        CHECK (std::abs (after[(size_t) p0 + 100] + 0.5f * before[(size_t) p0]) < 1e-5f && rest < 1e-6f,
               "insert posat mentre sona: acabat el fos només surt el processat (%.4f a +100; la resta, sec inclòs, %.7f)", after[(size_t) p0 + 100], rest);
    }

    std::printf ("--- Latència: envios i sortides alineats ---\n");
    {
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int ch1 = ids[1], ch2 = ids[2];
        auto& ins = *Model::node (m.strip (ch1), "ins");
        wing::JValue slot; slot.type = wing::JValue::Object; slot.make ("type")->setString ("test");
        ins.items.push_back (slot);
        auto fake = std::make_shared<FakeInsert> (100, 1.0f);
        InsertResolver res = [&] (int id, int k, const wing::JValue&) -> std::shared_ptr<InsertProcessor> { return id == ch1 && k == 0 ? fake : nullptr; };
        Engine e; e.prepare (48000); e.publish (m.state (res));
        m.setOut (2, ch2, TapPre, 0);                              // sortida directa del canal 2
        e.publish (m.state (res));
        Card c (256, 2, 3);
        c.run (e);                                                 // (una tira nova entra amb una rampa curta)
        c.in[0][10] = 1.0f; c.in[1][10] = 1.0f;                    // impuls a les dues entrades
        std::vector<float> L, D;
        for (int b = 0; b < 2; ++b) { c.run (e); L.insert (L.end(), c.out[0].begin(), c.out[0].end()); D.insert (D.end(), c.out[2].begin(), c.out[2].end()); c.in[0][10] = c.in[1][10] = 0.0f; }
        int pk = 0; for (int i = 0; i < (int) L.size(); ++i) if (std::abs (L[(size_t) i]) > std::abs (L[(size_t) pk])) pk = i;
        int pd = 0; for (int i = 0; i < (int) D.size(); ++i) if (std::abs (D[(size_t) i]) > std::abs (D[(size_t) pd])) pd = i;
        CHECK (pk == 110 && near (L[(size_t) pk], 2 * 0.70710678, 1e-4) && e.latency() == 100,
               "insert amb 100 mostres de latència al canal 1: al main els dos canals arriben junts (pic a %d, %.3f = la suma)", pk, L[(size_t) pk]);
        CHECK (pd == 110, "la sortida directa del canal 2 (sense latència) s'alinea amb el main (pic a %d)", pd);
        // el 1176 (circuit) també té latència (31 mostres)
        Model f; f.newScene (2);
        const int a = mainFirst (f)[1];
        f.setDynModel (a, "dyn", "1176-C"); f.setFlag (a, "dyn/on", true); f.setNum (a, "dyn/in", -48); f.setNum (a, "dyn/out", 0);
        Engine e2; e2.prepare (48000); e2.publish (f.state());
        Card c2 (256, 2, 2); c2.run (e2);
        CHECK (e2.latency() == wing::Fet1176Circuit::kLatency, "1176 (circuit) al COMP: %d mostres de latència compensades", e2.latency());
    }

    std::printf ("--- DELAY de les tires ---\n");
    {
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int ch1 = ids[1], ch2 = ids[2];
        auto sigOf = [&] (int id) { for (const auto& x : m.state().strips) if (x.id == id) return x.sig; return std::string(); };
        const std::string sig0 = sigOf (ch1);
        m.setOut (2, ch1, TapInput, 0);                            // la presa d'entrada del canal 1: no es retarda
        Engine e; e.prepare (48000);
        Card c (256, 2, 3);
        // on: un impuls al canal 1 i on surt (al main i a la sortida de la presa d'entrada)
        auto peaks = [&] (int& pm, int& pi)
        {
            c.run (e, 12);                                         // (el fos d'encendre o canviar: 20 ms, i el retard que s'omple)
            c.in[0][10] = 1.0f;
            std::vector<float> L, I;
            for (int b = 0; b < 4; ++b) { c.run (e); L.insert (L.end(), c.out[0].begin(), c.out[0].end()); I.insert (I.end(), c.out[2].begin(), c.out[2].end()); c.in[0][10] = 0.0f; }
            pm = 0; for (int i = 0; i < (int) L.size(); ++i) if (std::abs (L[(size_t) i]) > std::abs (L[(size_t) pm])) pm = i;
            pi = 0; for (int i = 0; i < (int) I.size(); ++i) if (std::abs (I[(size_t) i]) > std::abs (I[(size_t) pi])) pi = i;
        };
        int pm = 0, pi = 0;
        e.publish (m.state()); peaks (pm, pi);
        const int off0 = pm;
        m.setFlag (ch1, "dly/on", true); m.setNum (ch1, "dly/ms", 10);     // 480 mostres
        e.publish (m.state()); peaks (pm, pi);
        CHECK (pm == off0 + 480 && pi == 10 && e.latency() == 0 && sigOf (ch1) == sig0,
               "DELAY de 10 ms al canal 1: al main arriba 480 mostres tard (%d -> %d); la presa d'entrada no (%d); no es compensa (latència %d) ni reconfigura la tira",
               off0, pm, pi, e.latency());
        m.setNum (ch1, "dly/ms", 5);
        e.publish (m.state()); peaks (pm, pi);
        const int at5 = pm;
        m.setFlag (ch1, "dly/on", false);
        e.publish (m.state()); peaks (pm, pi);
        CHECK (at5 == off0 + 240 && pm == off0, "canviar-lo a 5 ms (%d) i apagar-lo (%d) mentre sona", at5 - off0, pm - off0);
        // encendre'l no fa clic: fon des de 0 (el pic de la diferència entre mostres seguides, amb un sinus)
        Model s; s.newScene (1);
        const int a = mainFirst (s)[1];
        Engine e2; e2.prepare (48000); e2.publish (s.state());
        Card c2 (256, 1, 1);
        float last = 0, jump = 0;
        long t = 0;
        for (int b = 0; b < 40; ++b)
        {
            if (b == 10) { s.setFlag (a, "dly/on", true); s.setNum (a, "dly/ms", 100); e2.publish (s.state()); }
            for (auto& v : c2.in[0]) v = 0.5f * (float) std::sin (2 * M_PI * 200.0 * (double) t++ / 48000.0);
            c2.run (e2);
            for (float v : c2.out[0]) { if (b > 2) jump = std::max (jump, std::abs (v - last)); last = v; }
        }
        CHECK (jump < 0.02f, "encendre un DELAY de 100 ms mentre sona: sense clic (salt màxim %.4f)", jump);
        // al JSON, enganxar i escenes
        Model l; CHECK (l.load (m.save()) && ! l.getFlag (ch1, "dly/on") && l.getNum (ch1, "dly/ms", -1) == 5, "es desa al xou");
        m.setFlag (ch1, "dly/on", true);
        auto uid = [] { return std::string ("u"); };
        const wing::JValue dj = Model::modsJson (Model::ModDelay);
        CHECK (m.pasteStrip (ch2, m.copyStrip (ch1), Model::ModDelay, uid) == 1 && m.getFlag (ch2, "dly/on") && m.getNum (ch2, "dly/ms", 0) == 5
               && Model::modsOf (&dj, 0) == Model::ModDelay && Model::modKey (Model::ModDelay) == std::string ("delay"),
               "enganxar el DELAY d'una tira a una altra (mòdul \"delay\")");
        const wing::JValue pic = m.picture();
        m.setNum (ch1, "dly/ms", 50);
        Model::Scope noDly; noDly.mods = Model::ModAll & ~Model::ModDelay;
        m.recall (pic, noDly);
        const double kept = m.getNum (ch1, "dly/ms", 0);
        Model::Scope onlyDly; onlyDly.mods = Model::ModDelay;
        m.recall (pic, onlyDly);
        CHECK (kept == 50 && m.getNum (ch1, "dly/ms", 0) == 5, "escenes: l'abast sense DELAY no el toca (%.0f ms); amb DELAY, el crida (%.0f ms)", kept, m.getNum (ch1, "dly/ms", 0));
    }

    std::printf ("--- GANGS: tires que es mouen juntes ---\n");
    {
        Model m; m.newScene (4);
        const auto ids = mainFirst (m);
        const int c1 = ids[1], c2 = ids[2], c3 = ids[3], c4 = ids[4];
        const int bus = m.addStrip (Kind::Bus, true), bus2 = m.addStrip (Kind::Bus, true);
        const int g = m.addGang ("VEUS", "E0562B", Model::ModFader | Model::ModMute | Model::ModEq | Model::ModSends | Model::ModDyn);
        m.setGangStrips (g, { c1, c2, c3 });
        m.setGangOn (g, false);                                    // (apagat: cada tira, el seu valor)
        m.setNum (c1, "fdr", 0); m.setNum (c2, "fdr", -10); m.setNum (c3, "fdr", -144); m.setNum (c4, "fdr", 0);
        m.addEqBand (c1, mixer::pq::Bell, 1000, 0, 1); m.addEqBand (c2, mixer::pq::Bell, 500, 3, 1);
        m.addSend (c2, bus2, 0.0f, TapPost);                       // (l'envio al bus és a una altra posició a cada tira)
        m.addSend (c1, bus, 0.0f, TapPost); m.addSend (c2, bus, -10.0f, TapPost);
        CHECK (m.getNum (c2, "fdr", 99) == -10, "un gang apagat no mou les altres tires");
        m.setGangOn (g, true);
        m.setNum (c1, "fdr", -5);
        const double a2 = m.getNum (c2, "fdr", 0), a3 = m.getNum (c3, "fdr", 0);
        m.setNum (c1, "fdr", 10);
        CHECK (std::abs (a2 + 20) < 1e-3 && a3 == -144 && std::abs (m.getNum (c2, "fdr", 0)) < 1e-3 && std::abs (m.getNum (c3, "fdr", 0) + 20) < 1e-3
               && m.getNum (c4, "fdr", 99) == 0,
               "el fader, en relatiu (recorregut de fader): -10 -> %.1f -> %.1f; -oo -> %.0f -> %.1f; la que no és del gang, quieta", a2, m.getNum (c2, "fdr", 0), a3, m.getNum (c3, "fdr", 0));
        m.setFlag (c3, "mute", true);
        CHECK (m.getFlag (c1, "mute") && m.getFlag (c2, "mute") && ! m.getFlag (c4, "mute"), "el mute: el mateix a totes");
        m.setNum (c1, "eq/bands/0/f", 2000); m.setNum (c1, "eq/bands/0/g", -6);
        CHECK (std::abs (m.getNum (c2, "eq/bands/0/f", 0) - 1000) < 1e-6 && std::abs (m.getNum (c2, "eq/bands/0/g", 0) + 3) < 1e-6 && m.eqBandCount (c3) == 0,
               "l'EQ: la freqüència en proporció (500 -> %.0f Hz), el guany sumant (3 -> %.1f dB); on no hi ha la banda, res",
               m.getNum (c2, "eq/bands/0/f", 0), m.getNum (c2, "eq/bands/0/g", 0));
        m.setNum (c1, m.sendPath (c1, bus) + "/lvl", -10);
        CHECK (std::abs (m.getNum (c2, m.sendPath (c2, bus) + "/lvl", 0) + 30) < 1e-3 && m.getNum (c2, m.sendPath (c2, bus2) + "/lvl", 99) == 0,
               "l'envio al mateix bus (a una altra posició): -10 -> %.1f dB; el de l'altre bus, quiet", m.getNum (c2, m.sendPath (c2, bus) + "/lvl", 0));
        m.setNum (c1, "pan", 50);
        CHECK (m.getNum (c2, "pan", 99) == 0, "el PAN no és del gang: no es mou");
        m.setDynModel (c2, "dyn", "LA2A-C");
        m.setGangOn (g, false); m.setNum (c1, "dyn/peak", 30); m.setGangOn (g, true);
        m.setNum (c2, "dyn/peak", 50);                             // (20 -> 50: +30)
        CHECK (m.getText (c1, "dyn/mdl") == "LA2A-C" && m.getText (c3, "dyn/mdl") == "LA2A-C" && m.getText (c4, "dyn/mdl") != "LA2A-C"
               && std::abs (m.getNum (c1, "dyn/peak", 0) - 60) < 1e-6,
               "la DINÀMICA: el model a totes; els valors, en relatiu (30 -> %.0f)", m.getNum (c1, "dyn/peak", 0));
        // una tira, d'un sol gang; esborrar-la la treu; es desa al xou
        const int g2 = m.addGang ("B", "", Model::ModAll);
        m.setGangStrips (g2, { c3, c4 });
        CHECK (m.gangOf (c3) == g2 && m.gangStrips (g) == std::vector<int> ({ c1, c2 }) && m.gangMods (g2) == Model::kGangMods,
               "una tira és d'un sol gang (passa a l'altre); el nom i el color no es lliguen mai");
        m.removeStrip (c4);
        Model l;
        CHECK (m.gangStrips (g2) == std::vector<int> ({ c3 }) && l.load (m.save()) && l.gangCount() == 2 && l.gangName (0) == "VEUS"
               && l.gangStrips (0) == std::vector<int> ({ c1, c2 }) && l.gangMods (0) == m.gangMods (0) && l.gangOn (0),
               "esborrar una tira la treu del gang; els gangs es desen amb el xou");
        // les escenes no els toquen
        const wing::JValue pic = m.picture();
        m.removeGang (g2);
        m.recall (pic, Model::Scope {});
        CHECK (m.gangCount() == 1, "les escenes no toquen els gangs");
    }

    std::printf ("--- EQ: la FabFilter Pro-Q 3 (ProEq.h) ---\n");
    {
        namespace pq = mixer::pq;
        // contra la Pro-Q 3 de veritat (tests/proq3_refs.h, de tools/proq3/): la resposta a 32 freqüències. La campana,
        // exacta; la resta, fins a fs/10, a menys de 0,8 dB; més amunt (a prop de Nyquist) s'hi aparta més
        double bellErr = 0, lowErr = 0, highErr = 0;
        int n = 0;
        const char* worstLow = "";
        for (const auto& r : kProQ3Refs)
        {
            pq::Band b; b.shape = pq::shapeOf (r.shape); b.f = r.f; b.g = r.g; b.q = r.q; b.slope = r.slope;
            pq::Sos sos[pq::kMaxSos];
            const int ns = pq::design (b, r.fs, sos);
            double e = 0;
            for (int i = 0; i < 32; ++i)
            {
                const double f = 20.0 * std::pow (1000.0, i / 31.0);
                if (r.db[i] < -40 || f > 0.45 * r.fs) continue;
                e = std::max (e, std::abs (pq::magDb (sos, ns, f, r.fs) - r.db[i]));
            }
            if (b.shape == pq::Bell) bellErr = std::max (bellErr, e);
            else if (r.f <= r.fs / 10) { if (e > lowErr) worstLow = r.shape; lowErr = std::max (lowErr, e); }
            else highErr = std::max (highErr, e);
            ++n;
        }
        CHECK (bellErr < 0.01 && lowErr < 0.8 && highErr < 6.0,
               "%d bandes contra la Pro-Q 3: campana %.4f dB; la resta fins a fs/10 %.2f dB (%s); més amunt %.2f dB", n, bellErr, lowErr, worstLow, highErr);
        // totes les formes i pendents, a 44,1 / 48 / 96 / 192 kHz i de 10 Hz a 30 kHz: estables i sense NaN
        int bad = 0, tried = 0;
        for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int sh = 0; sh < pq::kShapes; ++sh)
                for (int sl : pq::kSlopes)
                    for (double f : { 10.0, 100.0, 1000.0, 10000.0, 19000.0, 30000.0 })
                        for (double q : { 0.025, 0.7, 4.0, 40.0 })
                        {
                            pq::Band b; b.shape = sh; b.slope = sl; b.f = f; b.q = q; b.g = 18;
                            pq::Sos s[pq::kMaxSos];
                            const int ns = pq::design (b, fs, s);
                            ++tried;
                            bool ok = ns > 0;
                            for (int i = 0; i < ns; ++i)
                                ok = ok && std::isfinite (s[i].b0 + s[i].b1 + s[i].b2 + s[i].a1 + s[i].a2) && std::abs (s[i].a2) < 1.0 && std::abs (s[i].a1) < 1.0 + s[i].a2;
                            if (! ok) ++bad;
                        }
        CHECK (bad == 0, "%d bandes (totes les formes i pendents, de 10 Hz a 30 kHz, a 44,1-192 kHz): totes estables (%d no)", tried, bad);
        // el model: fins a 24 bandes; afegir i treure
        Model m; m.newScene (1);
        const int ch = mainFirst (m)[1];
        int last = 0;
        for (int k = 0; k < 25; ++k) last = m.addEqBand (ch, pq::Bell, 100 + 100 * k, 1, 1);
        const int full = m.eqBandCount (ch);
        m.removeEqBand (ch, 0);
        CHECK (full == 24 && last == -1 && m.eqBandCount (ch) == 23 && m.getNum (ch, "eq/bands/0/f", 0) == 200, "fins a 24 bandes; treure'n una");
        // les escenes d'abans (l'EQ de la WING: "type"): es converteixen amb el mateix so
        {
            Model o; o.newScene (1);
            const int c = mainFirst (o)[1];
            wing::JValue* bands = Model::node (o.strip (c), "eq/bands");
            const struct { const char* t; double f, g, q; } old[] = { { "LCUT", 80, 0, 0.7 }, { "LSHV", 150, -4, 0.7 }, { "PEQ", 400, 0, 1 },
                                                                     { "PEQ", 1200, 5, 2 }, { "HSHV", 8000, 3, 0.9 } };
            for (const auto& b : old)
            {
                wing::JValue v; v.type = wing::JValue::Object;
                v.make ("type")->setString (b.t); v.make ("f")->setNumber (b.f); v.make ("g")->setNumber (b.g); v.make ("q")->setNumber (b.q);
                bands->items.push_back (v);
            }
            Model r;
            const bool loaded = r.load (o.save());
            const auto st = r.state();
            const auto& eq = st.strips[(size_t) r.indexOf (c)].eq;
            double worst = 0;
            for (double f : { 30.0, 80.0, 150.0, 400.0, 1200.0, 3000.0, 8000.0 })
            {
                double was = 0, now = 0;
                for (const auto& b : old)
                {
                    m32::EqBand e;
                    const int t = std::string (b.t) == "LCUT" ? m32::map::LCut : std::string (b.t) == "LSHV" ? m32::map::LShv
                                : std::string (b.t) == "HSHV" ? m32::map::HShv : m32::map::PEQ;
                    e.set (t, t == m32::map::LCut, 96000.0, b.f, b.g, b.q);
                    was += e.magnitudeDb (f, 96000.0);
                }
                for (const auto& b : eq) now += pq::bandDb (b, f, 96000.0);
                worst = std::max (worst, std::abs (now - was));
            }
            CHECK (loaded && eq.size() == 4 && r.getText (c, "eq/bands/0/shape") == "LCUT" && r.getText (c, "eq/bands/2/shape") == "BELL"
                       && std::abs (r.getNum (c, "eq/bands/2/q", 0) - 2.0 * std::sqrt (2.0)) < 1e-6 && worst < 0.05,
                   "una escena d'abans: les bandes passen a la Pro-Q (la plana no hi és), amb el mateix so (%.3f dB, fins a 8 kHz)", worst);
        }
        // sona: una campana de +12 dB a 1 kHz al canal, i un sinus d'1 kHz
        {
            Model o; o.newScene (1);
            const auto ids = mainFirst (o);
            const int c = ids[1];
            o.addEqBand (c, pq::Bell, 1000, 12, 1);
            Engine e; e.prepare (48000);
            e.publish (o.state());
            Card cd (256, 1, 2);
            double pk = 0;
            long t = 0;
            for (int b = 0; b < 200; ++b)
            {
                for (int i = 0; i < 256; ++i, ++t) cd.in[0][(size_t) i] = 0.1f * (float) std::sin (2.0 * M_PI * 1000.0 * (double) t / 48000.0);
                cd.run (e);
                if (b > 100) for (float v : cd.out[0]) pk = std::max (pk, (double) std::abs (v));
            }
            const double gain = 20.0 * std::log10 (pk / (0.1 * 0.70710678));
            CHECK (std::abs (gain - 12.0) < 0.05, "una campana de +12 dB a 1 kHz: el sinus d'1 kHz surt %.2f dB més fort", gain);
        }
    }

    std::printf ("--- EQ: les bandes dinàmiques de la Pro-Q 3 (pq::Dynamics) ---\n");
    {
        namespace pq = mixer::pq;
        // contra la Pro-Q 3 de veritat (tests/proq3_dyn_refs.h, de tools/proq3/dinamica.py): els mateixos senyals, i el
        // guany mesurat igual (lock-in a la freqüència del to)
        constexpr double FS = 48000.0;
        double worst[4] = {}, rmsB = 0, rmsA = 0;
        int nB = 0, nA = 0;
        std::string worstName[4];
        for (const auto& c : proq3dyn::cases)
        {
            std::vector<double> lv;
            auto seg = [&] (double l, double s) { lv.insert (lv.end(), (size_t) (s * FS), l); };
            if (c.kind == 'S' || c.kind == 'T') for (int i = 0; i <= 40; ++i) seg (-80.0 + 2.0 * i, 0.5);
            else if (c.kind == 'B') for (auto [l, s] : { std::pair { -60.0, 1.0 }, { -20.0, 1.0 }, { -50.0, 2.0 }, { -20.0, 0.05 }, { -50.0, 1.0 }, { -30.0, 1.0 }, { -50.0, 1.5 } }) seg (l, s);
            else { seg (c.l1, c.dur); seg (-50.0, 4.0); }
            const size_t n = lv.size();
            std::vector<float> x (n), y (n);
            for (size_t i = 0; i < n; ++i)
            {
                const double t = (double) i / FS;
                double v = std::pow (10.0, lv[i] / 20.0) * std::sin (2.0 * M_PI * c.tone * t);
                if (c.kind == 'T') v += 1e-4 * std::sin (2.0 * M_PI * c.probe * t);
                x[i] = y[i] = (float) v;
            }
            pq::Band b;
            b.shape = pq::shapeOf (c.shape); b.f = c.f; b.q = c.q; b.dyn = true; b.range = c.range; b.thr = c.thr; b.autoThr = c.autoThr;
            static pq::Eq eq;                                       // (gran: fora de la pila)
            eq.configure (&b, 1, FS);
            eq.reset();
            for (size_t i = 0; i < n; i += 256) eq.process (y.data() + i, nullptr, (int) std::min<size_t> (256, n - i));
            const double fr = c.kind == 'T' ? c.probe : c.tone;
            double e = 0, ss = 0;
            for (int k = 0; k < c.n; ++k)
            {
                const int a = c.at[k], len = c.len[k];
                std::complex<double> X, Y;
                for (int i = 0; i < len; ++i)
                {
                    const double w = len >= 2400 ? 0.42 - 0.5 * std::cos (2 * M_PI * i / (len - 1)) + 0.08 * std::cos (4 * M_PI * i / (len - 1)) : 1.0;
                    const auto ph = w * std::polar (1.0, -2.0 * M_PI * fr * (double) (a + i) / FS);     // (w pot ser -1e-17: polar no ho vol)
                    X += (double) x[(size_t) (a + i)] * ph; Y += (double) y[(size_t) (a + i)] * ph;
                }
                const double d = 20.0 * std::log10 (std::abs (Y) / std::abs (X)) - c.db[k];
                e = std::max (e, std::abs (d)); ss += d * d;
            }
            const int cat = c.kind == 'S' ? 0 : c.kind == 'T' ? 1 : c.kind == 'B' ? 2 : 3;
            if (e > worst[cat]) { worst[cat] = e; worstName[cat] = c.name; }
            if (cat == 2) { rmsB += ss; nB += c.n; }
            if (cat == 3) { rmsA += ss; nA += c.n; }
        }
        rmsB = std::sqrt (rmsB / std::max (1, nB)); rmsA = std::sqrt (rmsA / std::max (1, nA));
        CHECK (worst[0] < 0.2, "la corba estàtica (campana, prestatgeries, Tilt, Auto) contra la Pro-Q: %.2f dB (%s)", worst[0], worstName[0].c_str());
        CHECK (worst[1] < 0.4, "el detector (un to lluny de la banda) contra la Pro-Q: %.2f dB (%s)", worst[1], worstName[1].c_str());
        CHECK (rmsB < 0.15 && worst[2] < 1.5, "l'atac i l'alliberament contra la Pro-Q: %.3f dB rms, %.2f dB el pitjor punt (%s)", rmsB, worst[2], worstName[2].c_str());
        CHECK (rmsA < 0.25 && worst[3] < 0.8, "el llindar Auto contra la Pro-Q: %.3f dB rms, %.2f dB el pitjor punt (%s)", rmsA, worst[3], worstName[3].c_str());

        // els talls, el Notch i el Band Pass no són dinàmics (com la Pro-Q: el rang no hi fa res)
        {
            bool ok = true;
            for (int sh = 0; sh < pq::kShapes; ++sh)
            {
                pq::Band b; b.shape = sh; b.range = -12; b.dyn = true;
                ok = ok && pq::isDynamic (b) == pq::hasGain (sh);
            }
            pq::Band b; b.range = -12;
            CHECK (ok && ! pq::isDynamic (b), "només són dinàmiques les formes amb guany (Bell, prestatgeries, Tilt), i amb DIN encès (per defecte, no)");
        }
        // moure una banda dinàmica (configure de nou) no la fa començar de zero
        {
            static pq::Eq eq;
            pq::Band b; b.dyn = true; b.range = -12; b.thr = -40; b.autoThr = false;
            eq.configure (&b, 1, FS);
            std::vector<float> s (4800);
            for (int blk = 0; blk < 20; ++blk)
            {
                for (size_t i = 0; i < s.size(); ++i) s[i] = 0.1f * (float) std::sin (2.0 * M_PI * 1000.0 * (double) (blk * 4800 + (int) i) / FS);
                eq.process (s.data(), nullptr, (int) s.size());
            }
            const double before = eq.dynDb (0);
            b.f = 1100;
            eq.configure (&b, 1, FS);
            const double after = eq.dynDb (0);
            b.shape = pq::LowShelf;
            eq.configure (&b, 1, FS);
            CHECK (before < -11.9 && std::abs (after - before) < 1e-9 && eq.dynDb (0) == 0.0,
                   "moure una banda dinàmica no fa salts (%.2f -> %.2f dB); canviar-ne la forma, sí que la torna a començar", before, after);
        }
        // el model: les claus (una banda nova, una escena d'abans sense), desar i enganxar
        {
            Model o; o.newScene (2);
            const auto ids = mainFirst (o);
            const int c = ids[1], c2 = ids[2];
            o.addEqBand (c, pq::Bell, 1000, 0, 1);
            const bool keys = o.has (c, "eq/bands/0/dyn") && ! o.getFlag (c, "eq/bands/0/dyn") && o.getNum (c, "eq/bands/0/range", 9) == 0 && o.getFlag (c, "eq/bands/0/auto")
                           && o.getNum (c, "eq/bands/0/thr", 0) == -30;
            wing::JValue* b0 = Model::node (o.strip (c), "eq/bands/0");
            for (const char* k : { "dyn", "range", "auto", "thr" })
                b0->members.erase (std::remove_if (b0->members.begin(), b0->members.end(), [&] (const auto& v) { return v.first == k; }), b0->members.end());
            Model r;
            const bool loaded = r.load (o.save());
            const bool added = r.has (c, "eq/bands/0/dyn") && ! r.getFlag (c, "eq/bands/0/dyn") && r.has (c, "eq/bands/0/range") && r.getFlag (c, "eq/bands/0/auto");
            r.setFlag (c, "eq/bands/0/dyn", true); r.setNum (c, "eq/bands/0/range", -9); r.setFlag (c, "eq/bands/0/auto", false); r.setNum (c, "eq/bands/0/thr", -45);
            Model r2;
            r2.load (r.save());
            const auto st = r2.state();
            const auto& bd = st.strips[(size_t) r2.indexOf (c)].eq[0];
            r2.pasteSection (c2, "eq", r2.copySection (c, "eq"));
            CHECK (keys && loaded && added && bd.range == -9 && ! bd.autoThr && bd.thr == -45 && bd.dyn && r2.getNum (c2, "eq/bands/0/range", 0) == -9,
                   "les claus de la dinàmica: una banda nova les té (apagada), una escena d'abans les rep, es desen i s'enganxen");
        }
        // sona al motor: una campana dinàmica (-10 dB, llindar -40) al canal; un to fort la fa baixar, i el mesurador ho diu
        {
            Model o; o.newScene (1);
            const auto ids = mainFirst (o);
            const int c = ids[1];
            o.addEqBand (c, pq::Bell, 1000, 3, 1);
            o.setNum (c, "eq/bands/0/range", -10); o.setFlag (c, "eq/bands/0/auto", false); o.setNum (c, "eq/bands/0/thr", -40);
            Engine e; e.prepare (48000);
            e.publish (o.state());
            Card cd0 (256, 1, 2);
            double pk0 = 0;
            for (int b = 0; b < 100; ++b)
            {
                for (int i = 0; i < 256; ++i) cd0.in[0][(size_t) i] = (float) (0.3 * std::sin (2.0 * M_PI * 1000.0 * (double) (b * 256 + i) / 48000.0));
                cd0.run (e);
                if (b > 60) for (float v : cd0.out[0]) pk0 = std::max (pk0, (double) std::abs (v));
            }
            const double off = 20.0 * std::log10 (pk0 / (0.3 * 0.70710678));
            CHECK (std::abs (off - 3.0) < 0.05, "amb RANG però DIN apagat (per defecte), la banda és estàtica: +%.2f dB a -10 dBFS", off);
            o.setFlag (c, "eq/bands/0/dyn", true);
            e.publish (o.state());
            Card cd (256, 1, 2);
            auto level = [&] (double amp)
            {
                double pk = 0;
                long t = 0;
                for (int b = 0; b < 200; ++b)
                {
                    for (int i = 0; i < 256; ++i, ++t) cd.in[0][(size_t) i] = (float) (amp * std::sin (2.0 * M_PI * 1000.0 * (double) t / 48000.0));
                    cd.run (e);
                    if (b > 150) for (float v : cd.out[0]) pk = std::max (pk, (double) std::abs (v));
                }
                return 20.0 * std::log10 (pk / (amp * 0.70710678));
            };
            const double quiet = level (0.001), loud = level (0.3);
            const auto m = e.meters (c);
            const double shown = m ? m->eqDyn[0].load() : 0.0;
            CHECK (std::abs (quiet - 3.0) < 0.1 && std::abs (loud - (3.0 - 10.0)) < 0.1 && std::abs (shown + 10.0) < 0.1,
                   "al motor: a -60 dBFS la campana fa +%.2f dB; a -10 dBFS, %.2f dB (+3 - 10); el mesurador diu %.2f dB", quiet, loud, shown);
        }
    }

    std::printf ("--- Un plugin al lloc GATE / COMP ---\n");
    {
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int ch1 = ids[1], ch2 = ids[2];
        const bool set = m.setDynPlugin (ch1, "gate", { { "uid", "u1" }, { "type", "plugin" }, { "name", "Prova" } });
        const auto paths = m.pluginPaths (ch1);
        CHECK (set && m.getText (ch1, "gate/mdl") == kPluginModel && paths.size() == 1 && paths[0] == "gate/plugin" && m.getText (ch1, "gate/plugin/name") == "Prova",
               "setDynPlugin: el lloc GATE té el plugin (mdl PLUGIN, gate/plugin)");
        auto fake = std::make_shared<FakeInsert> (100, 0.5f);
        int asked = 0;
        InsertResolver res = [&] (int id, int k, const wing::JValue& v) -> std::shared_ptr<InsertProcessor>
        {
            if (id == ch1 && (k == kGateSlot || k == kDynSlot) && Model::text (&v, "uid") == "u1") { ++asked; return fake; }
            return nullptr;
        };
        Engine e; e.prepare (48000);
        Card c (256, 2, 2);
        auto peak = [&]
        {
            e.publish (m.state (res));
            for (int b = 0; b < 4; ++b) c.run (e);                 // (que acabin les rampes)
            c.in[0][10] = 1.0f;
            std::vector<float> L;
            for (int b = 0; b < 2; ++b) { c.run (e); L.insert (L.end(), c.out[0].begin(), c.out[0].end()); c.in[0][10] = 0.0f; }
            int pk = 0; for (int i = 0; i < (int) L.size(); ++i) if (std::abs (L[(size_t) i]) > std::abs (L[(size_t) pk])) pk = i;
            return std::make_pair (pk, L[(size_t) pk]);
        };
        auto [p0, v0] = peak();
        CHECK (asked > 0 && p0 == 10 && near (v0, 0.70710678, 1e-4) && e.latency() == 0, "GATE apagat: el plugin no sona ni té latència (pic a %d, %.3f)", p0, v0);
        m.setFlag (ch1, "gate/on", true);
        auto [p1, v1] = peak();
        CHECK (p1 == 110 && near (v1, 0.5 * 0.70710678, 1e-4) && e.latency() == 100 && e.stripLatency (ch1) == 100,
               "GATE encès: sona el plugin (pic a %d, %.3f) i la seva latència es compensa (%d)", p1, v1, e.latency());
        const std::string sig0 = m.state().strips[0].sig + m.state().strips[1].sig;
        m.setText (ch1, "gate/plugin/state", "abc");
        const std::string sig1 = m.state().strips[0].sig + m.state().strips[1].sig;
        CHECK (sig0 == sig1, "l'estat del plugin no reconfigura la tira (no és a la signatura)");
        // copiar el GATE a un altre canal: el mateix plugin amb el mateix estat, però un altre uid
        const bool pasted = m.pasteSection (ch2, "gate", m.copySection (ch1, "gate"));
        const std::string uid2 = m.getText (ch2, "gate/plugin/uid");
        CHECK (pasted && m.getText (ch2, "gate/mdl") == kPluginModel && ! uid2.empty() && uid2 != "u1" && m.getText (ch2, "gate/plugin/state") == "abc",
               "enganxar un GATE amb plugin: el mateix estat, un uid nou (%s)", uid2.c_str());
        Model t; t.newScene (1);
        const int tc = mainFirst (t)[1];
        const int mods = t.pasteStrip (tc, m.copyStrip (ch1), Model::ModGate, [] { return std::string ("nou"); });
        CHECK (mods == 1 && t.getText (tc, "gate/plugin/state") == "abc" && t.getText (tc, "gate/plugin/uid") != "u1", "enganxar la tira (mòdul GATE): també el plugin, amb un altre uid");
        // al COMP
        m.setDynModel (ch1, "gate", "GATE"); m.setFlag (ch1, "gate/on", false);
        m.setDynPlugin (ch1, "dyn", { { "uid", "u1" }, { "type", "plugin" }, { "name", "Prova" } });
        m.setFlag (ch1, "dyn/on", true);
        auto [p2, v2] = peak();
        CHECK (m.pluginPaths (ch1).size() == 1 && m.pluginPaths (ch1)[0] == "dyn/plugin" && p2 == 110 && near (v2, 0.5 * 0.70710678, 1e-4) && e.latency() == 100,
               "un altre model al GATE treu el plugin; al COMP sona igual (pic a %d, %.3f, latència %d)", p2, v2, e.latency());
    }

    std::printf ("--- Els models que surten als menús (mixer::shown) ---\n");
    {
        int shownFx = 0, reverbs = 0, others = 0;
        for (const auto& i : fxkit::catalog())
            if (mixer::shown::fx (i)) { ++shownFx; if (i.family == "REVERB") ++reverbs; else if (i.circuit == 0 && i.code != "RACKAMP") ++others; }
        CHECK (reverbs == 16 && shownFx == 16 + 5 && others == 0 && ! mixer::shown::fx (*fxkit::find ("ST-DL")) && mixer::shown::fx (*fxkit::find ("PSA1-C")),
               "+ EFECTE: les reverbs (%d), els circuits i el RACKAMP (%d en total); cap altre", reverbs, shownFx);
        int gate = 0, comp = 0;
        for (const auto& d : wing::dynLibrary()) { gate += mixer::shown::dyn (d.code, "gate"); comp += mixer::shown::dyn (d.code, "dyn"); }
        CHECK (gate == 4 && comp == 2 && mixer::shown::dyn ("PSE", "gate") && ! mixer::shown::dyn ("COMP", "gate") && ! mixer::shown::dyn ("B160", "dyn")
                   && mixer::shown::dyn ("1176-C", "gate") && mixer::shown::dyn ("SPLTD-C", "dyn"),
               "GATE: Gate/Expander, Expander, Source Extractor (i el Wave Designer); COMP: Compressor (i el Wave Designer); els circuits a tots dos");
        CHECK (mixer::shown::name ("WING Compressor") == "Compressor" && mixer::shown::name ("WING Gate/Expander") == "Gate/Expander" && mixer::shown::name ("LA Leveler") == "LA Leveler",
               "els noms sense \"WING \" al davant");
    }

    std::printf ("--- Sense talls quan canvia la latència ---\n");
    {
        // Dos canals al main. Mentre sona, al canal 1 hi entra un insert amb 100 mostres de latència, s'apaga, s'encén
        // i es treu (apagat). Abans, el retard nou de l'altre canal començava buit (100 mostres de silenci) i el
        // retard saltava (clic). Ara: amb un senyal continu (DC) la sortida no es mou gens; amb un sinus, cap salt.
        for (int sig = 0; sig < 2; ++sig)
        {
            Model m; m.newScene (2);
            const auto ids = mainFirst (m);
            const int ch1 = ids[1];
            std::shared_ptr<FakeInsert> fake;
            InsertResolver res = [&] (int id, int k, const wing::JValue&) -> std::shared_ptr<InsertProcessor> { return id == ch1 && k == 0 ? fake : nullptr; };
            Engine e; e.prepare (48000);
            Card c (256, 2, 2);
            long t = 0;
            const double w = 2.0 * 3.14159265358979 * 440.0 / 48000.0;
            std::vector<float> out;
            auto run = [&] (int blocks)
            {
                for (int b = 0; b < blocks; ++b)
                {
                    for (int i = 0; i < c.N; ++i, ++t)
                        c.in[0][(size_t) i] = c.in[1][(size_t) i] = sig == 0 ? 0.25f : 0.25f * (float) std::sin (w * (double) t);
                    c.run (e);
                    out.insert (out.end(), c.out[0].begin(), c.out[0].end());
                }
            };
            e.publish (m.state (res));
            run (20);
            const size_t from = out.size();
            fake = std::make_shared<FakeInsert> (100, 1.0f);
            m.addInsert (ch1, { { "type", "test" } });
            e.publish (m.state (res)); run (12);                                   // entra
            const int latIn = e.latency();
            m.setFlag (ch1, "ins/0/on", false); e.publish (m.state (res)); run (12);  // s'apaga
            m.setFlag (ch1, "ins/0/on", true);  e.publish (m.state (res)); run (12);  // s'encén
            m.setFlag (ch1, "ins/0/on", false); e.publish (m.state (res)); run (12);
            m.removeInsert (ch1, 0); fake = nullptr; e.publish (m.state (res)); run (8);   // es treu (ja apagat)
            e.collect();
            if (sig == 0)
            {
                const float ref = out[from - 1];
                float dev = 0.0f;
                for (size_t i = from; i < out.size(); ++i) dev = std::max (dev, std::abs (out[i] - ref));
                CHECK (latIn == 100 && ref > 0.3f && dev < 1e-4f,
                       "senyal continu: posar, apagar, encendre i treure un insert de 100 mostres de latència no fa cap tall (desviació %.6f de %.3f)", dev, ref);
            }
            else
            {
                float base = 0.0f, worst = 0.0f;
                for (size_t i = 1; i < from; ++i) base = std::max (base, std::abs (out[i] - out[i - 1]));
                for (size_t i = from; i < out.size(); ++i) worst = std::max (worst, std::abs (out[i] - out[i - 1]));
                CHECK (worst <= base * 1.05f, "sinus de 440 Hz: cap salt en els canvis (pas màxim %.5f; sense canvis %.5f)", worst, base);
            }
        }
    }

    std::printf ("--- RTA de l'EQ ---\n");
    {
        // Canal 1: un sinus d'1 kHz a -6 dBFS; canal 2: un de 5 kHz. L'RTA només mira la tira que se li diu, abans o
        // després de l'EQ (al canal 1, una campana d'1 kHz a +12 dB).
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int ch1 = ids[1], ch2 = ids[2];
        m.setFlag (ch1, "eq/on", true);
        m.addEqBand (ch1, mixer::pq::Bell, 1000, 12, 2 * 1.41421356);
        Engine e; e.prepare (48000);
        e.publish (m.state());
        Card c (256, 2, 2);
        long t = 0;
        auto run = [&] (int blocks)
        {
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < c.N; ++i, ++t)
                {
                    c.in[0][(size_t) i] = 0.5f * (float) std::sin (2.0 * 3.14159265358979 * 1000.0 * (double) t / 48000.0);
                    c.in[1][(size_t) i] = 0.5f * (float) std::sin (2.0 * 3.14159265358979 * 5000.0 * (double) t / 48000.0);
                }
                c.run (e);
            }
        };
        // la banda (de 100, de 20 Hz a 20 kHz) amb més nivell: la freqüència del centre i el nivell
        std::vector<float> sp;
        auto peak = [&] (double& hz) { int k = 0; for (int i = 1; i < (int) sp.size(); ++i) if (sp[(size_t) i] > sp[(size_t) k]) k = i; hz = 20.0 * std::pow (1000.0, (k + 0.5) / 100.0); return (double) sp[(size_t) k]; };
        run (4);
        const bool none = ! e.rtaSpectrum (sp, 100);
        e.setRta (ch1, false); run (24);
        double hzPre = 0, hzPost = 0, hz2 = 0;
        const bool got = e.rtaSpectrum (sp, 100);
        const double pre = got ? peak (hzPre) : -200;
        e.setRta (ch1, true); run (24); e.rtaSpectrum (sp, 100);
        const double post = peak (hzPost);
        e.setRta (ch2, true); run (24); e.rtaSpectrum (sp, 100);
        const double other = peak (hz2);
        e.setRta (-1, true); run (4);
        const bool stopped = ! e.rtaSpectrum (sp, 100) || (run (4), ! e.rtaSpectrum (sp, 100));
        CHECK (none && got && stopped, "l'RTA només treballa si se li diu una tira (sense: res; amb: espectre; apagat: res)");
        CHECK (near (hzPre, 1000, 80) && near (pre, -6.0, 1.5), "PRE EQ: el sinus d'1 kHz a -6 dBFS es veu a %.0f Hz, %.1f dBFS", hzPre, pre);
        CHECK (near (hzPost, 1000, 80) && near (post, 6.0, 1.5), "POST EQ (+12 dB a 1 kHz): %.0f Hz, %.1f dBFS", hzPost, post);
        CHECK (near (hz2, 5000, 300) && near (other, -6.0, 1.5), "l'altra tira (5 kHz): %.0f Hz, %.1f dBFS", hz2, other);
    }

    std::printf ("--- Escoltar l'entrada dels canals (Engine::setListen) ---\n");
    {
        // Canal 1 mono (+6 dB de guany), un d'estèreo i el canal 2, que no s'escolta. Cada anell rep l'entrada de la tira
        // després del guany (TapInput): la mono a L i R, l'estèreo cada costat al seu.
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int ch1 = ids[1], ch2 = ids[2];
        const int st = m.addStrip (Kind::Channel, true);
        m.setNum (ch1, "trim", 6);
        const int stL = (int) m.getNum (st, "in/l", -1), stR = (int) m.getNum (st, "in/r", -1);
        Engine e; e.prepare (48000);
        e.setListen ({ ch1, st });
        e.publish (m.state());
        Card c (256, 4, 2);
        for (int i = 0; i < c.N; ++i)
        {
            c.in[0][(size_t) i] = 0.25f; c.in[1][(size_t) i] = 0.5f;
            if (stL >= 0 && stL < 4) c.in[(size_t) stL][(size_t) i] = 0.1f;
            if (stR >= 0 && stR < 4) c.in[(size_t) stR][(size_t) i] = -0.2f;
        }
        c.run (e, 8);
        auto r1 = e.listenRing (ch1), rs = e.listenRing (st);
        std::vector<float> buf (2 * 4096);
        uint64_t first = 0;
        const int n1 = r1 != nullptr ? r1->read (buf.data(), 4096, first) : 0;
        const float a = n1 > 0 ? buf[(size_t) (2 * n1 - 2)] : 0.0f, b = n1 > 0 ? buf[(size_t) (2 * n1 - 1)] : 0.0f;
        const int ns = rs != nullptr ? rs->read (buf.data(), 4096, first) : 0;
        const float sl = ns > 0 ? buf[(size_t) (2 * ns - 2)] : 0.0f, sr = ns > 0 ? buf[(size_t) (2 * ns - 1)] : 0.0f;
        CHECK (n1 == 8 * 256 && near (a, 0.25 * 1.99526, 1e-4) && a == b, "canal mono: %d mostres, l'entrada amb el guany (%.4f) a L i R (%.4f)", n1, a, b);
        CHECK (ns == 8 * 256 && near (sl, 0.1, 1e-5) && near (sr, -0.2, 1e-5), "canal estèreo: L %.3f, R %.3f", sl, sr);
        CHECK (e.listenRing (ch2) == nullptr, "un canal que no s'escolta no té anell");
        // treure'n una tira i després parar: els anells se'n van del registre i el vell ja no rep res
        m.removeStrip (st);
        e.publish (m.state()); c.run (e, 2);
        const bool gone = e.listenRing (st) == nullptr && rs->available() == 0;
        e.setListen ({});
        e.publish (m.state()); c.run (e, 2);
        r1->read (buf.data(), 4096, first);
        c.run (e, 4);
        CHECK (gone && e.listenRing (ch1) == nullptr && r1->available() == 0, "tira esborrada o parar d'escoltar: sense anell, i el vell ja no rep res");
        // El d'abans del fader (la mescla automàtica): amb el guany, sense el fader ni el mute; a la vegada que l'entrada
        m.setNum (ch1, "fdr", -20); m.setFlag (ch1, "mute", true);
        e.setListen ({ ch1 }); e.setPreListen ({ ch1 });
        e.publish (m.state()); c.run (e, 4);
        auto pr = e.preRing (ch1), pi = e.preInRing (ch1);
        const int avPre = pr != nullptr ? pr->available() : -1, avIn = pi != nullptr ? pi->available() : -2;
        const int np = pr != nullptr ? pr->read (buf.data(), 4096, first) : 0;
        const float pa = np > 0 ? buf[(size_t) (2 * np - 2)] : 0.0f;
        const int ni = pi != nullptr ? pi->read (buf.data(), 4096, first) : 0;
        const float ia = ni > 0 ? buf[(size_t) (2 * ni - 2)] : 0.0f;
        CHECK (np > 0 && near (pa, 0.25 * 1.99526, 1e-4) && e.listenRing (ch1) != nullptr && e.preRing (ch2) == nullptr && e.preInRing (ch2) == nullptr
               && avPre == avIn && ni == np && near (ia, 0.25 * 1.99526, 1e-4),
               "abans del fader: %.4f (el guany, sense el fader de -20 ni el mute), i l'entrada al costat (%d i %d mostres), amb l'anell de l'escolta a part", pa, np, ni);
        e.setListen ({}); e.setPreListen ({});
        e.publish (m.state()); c.run (e, 2);
        CHECK (e.preRing (ch1) == nullptr && e.preInRing (ch1) == nullptr, "parar: sense anells");
    }

    std::printf ("--- La mescla automàtica dins el main (Engine::setPreListen amb el main, MixFit) ---\n");
    {
        // El canal 1, amb un insert de 100 mostres de latència; el 2, per un bus a -6 (sense anar directe al main) i amb
        // el fader a -3; el 3, enlloc. Els anells (abans del fader, i l'entrada del main) es llegeixen junts i, amb el
        // retard de cadascun fins al main, MixFit troba el camí de cada canal
        Model m; m.newScene (3);
        const auto ids = mainFirst (m);
        const int main = ids[0], ch1 = ids[1], ch2 = ids[2], ch3 = ids[3];
        auto& ins = *Model::node (m.strip (ch1), "ins");
        wing::JValue slot; slot.type = wing::JValue::Object; slot.make ("type")->setString ("test");
        ins.items.push_back (slot);
        auto fake = std::make_shared<FakeInsert> (100, 1.0f);
        InsertResolver res = [&] (int id, int k, const wing::JValue&) -> std::shared_ptr<InsertProcessor> { return id == ch1 && k == 0 ? fake : nullptr; };
        const int bus = m.addStrip (Kind::Bus, true);
        m.addSend (ch2, bus); m.removeSend (ch2, main); m.removeSend (ch3, main);
        m.setNum (bus, "fdr", -6); m.setNum (ch2, "fdr", -3);
        Engine e; e.prepare (48000);
        e.setPreListen ({ ch3, ch1, ch2 }, main);
        e.publish (m.state (res));
        const auto mix = e.mixRing();
        CHECK (mix != nullptr && e.preDelay (ch1) == 0 && e.preDelay (ch2) == 100 && e.preDelay (ch3) == 100,
               "l'entrada del main també s'escolta; el retard fins al main: el canal 1 (amb la latència) %d, el 2 %d, el 3 %d",
               e.preDelay (ch1), e.preDelay (ch2), e.preDelay (ch3));
        Card c (256, 3, 2);
        uint32_t seed = 7;
        auto noise = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) ((double) (seed >> 8) / 8388608.0 - 1.0); };
        mixer::automix::MixFit fit;
        std::vector<float> buf (2 * 8192), L[4], R[4];
        for (auto* v : { L, R }) for (int k = 0; k < 4; ++k) v[k].resize (8192);
        bool together = true;
        for (int b = 0; b < 48000 * 3 / 256; ++b)
        {
            for (auto& v : c.in) for (auto& x : v) x = 0.2f * noise();
            c.run (e);
            if (b % 16 != 15) continue;
            const int chs[3] = { ch1, ch2, ch3 };
            int n = mix->available();
            for (int id : chs) n = std::min (n, e.preRing (id)->available());
            uint64_t f0 = 0, f = 0;
            std::vector<mixer::automix::MixFit::Src> src;
            for (int k = 0; k < 3; ++k)
            {
                e.preRing (chs[k])->read (buf.data(), n, f);
                if (k == 0) f0 = f;
                together = together && f == f0;
                for (int i = 0; i < n; ++i) L[k][(size_t) i] = buf[(size_t) (2 * i)];
                src.push_back ({ chs[k], L[k].data(), nullptr, e.preDelay (chs[k]), m.getNum (chs[k], "fdr", 0) });
            }
            mix->read (buf.data(), n, f);
            together = together && f == f0;
            for (int i = 0; i < n; ++i) { L[3][(size_t) i] = buf[(size_t) (2 * i)]; R[3][(size_t) i] = buf[(size_t) (2 * i + 1)]; }
            fit.feed (src, L[3].data(), R[3].data(), n, 48000.0);
        }
        const auto p1 = fit.path (ch1), p2 = fit.path (ch2), p3 = fit.path (ch3);
        CHECK (together && p1.n >= 10 && near (p1.db, 0.0, 0.05) && near (p2.db, -6.0, 0.05) && p3.db < -60.0,
               "el camí fins al main: el canal 1, directe (%.2f dB), el 2, pel bus a -6 (%.2f; el seu fader, -3, no hi compta), el 3, enlloc (%.0f)",
               p1.db, p2.db, p3.db);
        // un canal més: tots els anells es tornen a fer, junts
        e.setPreListen ({ ch1, ch2, ch3 }, main);
        e.publish (m.state (res));
        const bool same = e.mixRing() == mix;
        e.setPreListen ({ ch1, ch2 }, main);
        e.publish (m.state (res));
        const bool fresh = e.mixRing() != mix && e.preRing (ch3) == nullptr;
        e.setPreListen ({});
        e.publish (m.state (res));
        CHECK (same && fresh && e.mixRing() == nullptr && e.preDelay (ch1) < 0,
               "les mateixes tires (en un altre ordre): els mateixos anells; unes altres: tots de nou; parar: cap");
    }

    std::printf ("--- La mescla automàtica (AutoMix.h) ---\n");
    {
        using namespace mixer::automix;
        auto sine = [] (double hz, float amp, double secs, Meter& mt, bool stereo = false, double t0 = 0.0)
        {
            std::vector<float> x ((size_t) (secs * 48000));
            for (size_t i = 0; i < x.size(); ++i) x[i] = amp * (float) std::sin (2.0 * 3.14159265358979 * hz * (t0 + (double) i / 48000.0));
            mt.feed (x.data(), stereo ? x.data() : nullptr, (int) x.size(), 48000.0);
        };
        // El volum ponderat K: un sinus d'1 kHz a 0 dBFS, -3,0 LUFS (BS.1770); en estèreo, 3 dB més; un de 30 Hz, molt menys
        Meter one, two, low;
        sine (1000, 1.0f, 6, one); sine (1000, 1.0f, 6, two, true); sine (30, 1.0f, 6, low);
        const auto l1 = one.level (-60), l2 = two.level (-60), l3 = low.level (-60);
        CHECK (near (l1.lufs, -3.01, 0.1) && near (l2.lufs - l1.lufs, 3.01, 0.05) && l3.lufs < l1.lufs - 8.0 && near (l1.playing, 0.29, 0.03),
               "1 kHz a 0 dBFS: %.2f LUFS; estèreo %+.2f; 30 Hz %.1f; ha sonat %.0f %% dels 20 s", l1.lufs, l2.lufs - l1.lufs, l3.lufs, 100.0 * l1.playing);
        // Només compten els moments en què la porta obriria: 12 s cantant (pics a -20 dBFS) i després 12 s de sang (-45), amb
        // el llindar de la porta a -35: el volum, el del cant, i ha sonat 8 s dels últims 20 (la sang no compta)
        Meter v;
        sine (1000, 0.1f, 12, v); sine (1000, 0.0056f, 12, v, false, 12.0);
        auto lv = v.level (-35);
        const auto all = v.level (-50);
        CHECK (near (lv.lufs, -23.0, 0.3) && near (lv.playing, 0.41, 0.03) && near (all.playing, 0.98, 0.03) && all.lufs < -25.0,
               "cant i sang, porta a -35: el volum, el del cant (%.1f LUFS), ha sonat el %.0f %% dels 20 s; amb la porta a -50 (per sota de la sang), "
               "tot hi compta (%.0f %%, %.1f LUFS)", lv.lufs, 100.0 * lv.playing, 100.0 * all.playing, all.lufs);
        sine (1000, 0.0056f, 10, v, false, 24.0);
        lv = v.level (-35);
        CHECK (lv.playing == 0.0f, "un micro de veu que fa 20 s que només sent la banda: no sona (no es toca)");
        // L'entrada (la que veu la porta) és la que decideix, no el so d'abans del fader (una porta tancada, o un fader de
        // l'EQ): l'entrada a -20 dBFS de pic, el so d'abans del fader 30 dB més avall
        Meter w;
        {
            std::vector<float> in (48000 * 6), pre (in.size());
            for (size_t i = 0; i < in.size(); ++i) { in[i] = 0.1f * (float) std::sin (2.0 * 3.14159265358979 * 1000.0 * (double) i / 48000.0); pre[i] = 0.0316f * in[i]; }
            w.feed (pre.data(), nullptr, in.data(), nullptr, (int) in.size(), 48000.0);
        }
        const auto lw = w.level (-35);
        CHECK (lw.playing > 0.25f && near (lw.lufs, -53.0, 0.3), "l'entrada decideix si sona (pics a -20, porta a -35) i el volum és el d'abans del fader (%.1f LUFS)", lw.lufs);
        // El pas: la veu (0 dB de la taula) a -20 LUFS i el bombo (-4) a -14, amb els faders a 0: el bombo ha de baixar
        // 10 dB respecte de la veu; sense canviar el volum de la mescla, la veu puja 5 i el bombo en baixa 5 (al marge de
        // ±6), però com a molt 0,15 dB per pas. Res si hi falta menys de mig dB
        std::vector<Chan> c (3);
        c[0] = { true, -20, 0, 0, 0, 0 }; c[1] = { true, -14, 0, -4, 0, 0 }; c[2] = { false, -30, -5, -6, 0, -5 };
        auto st = step (c, 0.15);
        CHECK (near (st.want[0], 5, 1e-6) && near (st.want[1], -5, 1e-6) && std::isnan (st.want[2]) && near (st.next[0], 0.15, 1e-9)
               && near (st.next[1], -0.15, 1e-9) && st.next[2] == -5, "veu %+.1f i bombo %+.1f (de 0,15 en 0,15); el que no sona es queda", st.want[0], st.want[1]);
        c[0].fader = 4.7; c[1].fader = -4.7;
        st = step (c, 0.15);
        CHECK (st.next[0] == 4.7 && st.next[1] == -4.7, "a menys de mig dB: no es mou");
        // un marge: amb el bombo 20 dB massa fort, com a molt 6 dB per sota d'on era
        c[0] = { true, -20, 0, 0, 0, 0 }; c[1] = { true, -4, 0, -4, 0, 0 };
        st = step (c, 100.0);
        CHECK (near (st.want[1], -6, 1e-6) && near (st.want[0], 6, 1e-6), "el marge: el bombo, com a molt a -6 (%.1f); la veu, a +6", st.want[1]);
        // un retoc a mà (la veu +3 per sobre del que voldria): es respecta i no canvia els altres
        c[0] = { true, -20, 8, 0, 3, 3 }; c[1] = { true, -14, -5, -4, 0, 0 };
        st = step (c, 100.0);
        CHECK (near (st.want[0], 8, 1e-6) && near (st.want[1], -5, 1e-6), "un retoc a mà de +3 a la veu: s'hi queda (%.1f), i el bombo també (%.1f)", st.want[0], st.want[1]);
        // l'acaben de moure (a +1, quan anava cap a +5): es queda on l'han deixat, amb el retoc que l'hi deixa (-4)
        c[0] = { true, -20, 1, 0, 0, 1, true }; c[1] = { true, -14, -5, -4, 0, 0 };
        st = step (c, 0.15);
        CHECK (near (st.want[0], 1, 1e-6) && st.next[0] == 1 && near (st.offset[0], -4, 1e-6) && near (st.want[1], -5, 1e-6),
               "un fader mogut a mà es queda on l'han deixat (%.1f; el retoc, %+.1f)", st.want[0], st.offset[0]);
        // amb la referència fixada (k0 = -15): la veu canta 3 dB més fort i només baixa ella (el retoc es queda); el bombo no es mou
        c[0] = { true, -17, 1, 0, -4, 1 }; c[1] = { true, -14, -5, -4, 0, 0 };
        st = step (c, 100.0, 6.0, 0.5, -15.0);
        CHECK (near (st.want[0], -2, 1e-6) && near (st.want[1], -5, 1e-6) && st.k0 == -15.0,
               "amb la referència fixada, la veu 3 dB més forta: només baixa ella (%.1f); el bombo es queda (%.1f)", st.want[0], st.want[1]);
        // MixFit: cada canal dins el main. El canal 1 hi arriba 50 mostres més tard, al mig (0,5 a cada costat: -3 dB) i
        // amb el fader a -1 (el camí, -2 dB); el 2 té sang de l'1 (hi comparteixen el 60 %) i hi arriba a 0,25 a cada costat
        // (-9 dB); el 3, estèreo, a 0,7 per L i 0,35 per R (-5,1 dB); el 4 no hi arriba. I al main, a més, una reverb (un
        // soroll que no és de cap canal, a -30 dB)
        {
            uint32_t seed = 1;
            auto noise = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) ((double) (seed >> 8) / 8388608.0 - 1.0); };
            const int N = 48000 * 4, kD1 = 50, kD = 20;
            std::vector<float> x1 (N), x2 (N), x3l (N), x3r (N), x4 (N), mL (N), mR (N);
            for (int i = 0; i < N; ++i) { x1[i] = 0.3f * noise(); x2[i] = 0.6f * x1[i] + 0.24f * noise(); x3l[i] = 0.3f * noise(); x3r[i] = 0.3f * noise(); x4[i] = 0.3f * noise(); }
            for (int i = 0; i < N; ++i)
            {
                const float a = i >= kD1 ? x1[i - kD1] : 0.0f, b = i >= kD ? x2[i - kD] : 0.0f, l = i >= kD ? x3l[i - kD] : 0.0f, r = i >= kD ? x3r[i - kD] : 0.0f;
                const float rev = 0.0095f * noise();
                mL[i] = 0.5f * a + 0.25f * b + 0.7f * l + rev; mR[i] = 0.5f * a + 0.25f * b + 0.35f * r + rev;
            }
            MixFit fit;
            for (int o = 0; o < N; o += 4800)
            {
                const std::vector<MixFit::Src> src { { 1, x1.data() + o, nullptr, kD1, -1.0 }, { 2, x2.data() + o, nullptr, kD, 0.0 },
                                                     { 3, x3l.data() + o, x3r.data() + o, kD, 0.0 }, { 4, x4.data() + o, nullptr, 0, 0.0 } };
                fit.feed (src, mL.data() + o, mR.data() + o, 4800, 48000.0);
            }
            const auto p1 = fit.path (1), p2 = fit.path (2), p3 = fit.path (3), p4 = fit.path (4);
            CHECK (p1.n == MixFit::kKeep && near (p1.db, -2.01, 0.05) && near (p2.db, -9.03, 0.05) && near (p3.db, -5.14, 0.1) && p4.db < -60.0,
                   "cada canal dins el main: el camí de l'1 %.2f dB (amb el fader a -1), el 2 (amb sang de l'1) %.2f, el 3 (estèreo) %.2f, "
                   "el 4 (no hi arriba) %.0f", p1.db, p2.db, p3.db, p4.db);
            fit.forget (2);
            CHECK (fit.path (2).n == 0 && fit.path (1).n == MixFit::kKeep, "oblidar-ne un (l'han canviat): es torna a mesurar");
        }
        // La veu dins la banda: la veu (un soroll) al main a 0,5 a cada costat i la banda (un altre) a 0,35: a 1-4 kHz, la
        // veu 3,1 dB per sobre (els dos amb el mateix espectre). Mentre no canta (l'entrada, per sota del llindar de la
        // porta), no es mesura
        {
            uint32_t seed = 3;
            auto noise = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) ((double) (seed >> 8) / 8388608.0 - 1.0); };
            const int N = 48000 * 7;
            std::vector<float> v (N), b (N), quiet (N), mL (N), mR (N);
            for (int i = 0; i < N; ++i) { v[i] = 0.3f * noise(); b[i] = 0.3f * noise(); quiet[i] = 0.001f * v[i]; mL[i] = mR[i] = 0.5f * v[i] + 0.35f * b[i]; }
            MixFit fit;
            auto feed = [&] (int from, int to, const float* in)
            {
                for (int o = from; o < to; o += 4800)
                    fit.feed ({ { 1, v.data() + o, nullptr, 0, 0.0, true, in + o, nullptr, -40.0f }, { 2, b.data() + o, nullptr, 0, 0.0 } },
                              mL.data() + o, mR.data() + o, 4800, 48000.0);
            };
            feed (0, N - 48000, v.data());
            const auto vo = fit.voice();
            feed (N - 48000, N, quiet.data());
            CHECK (vo.n == MixFit::kVoiceKeep && near (vo.db, 3.10, 0.15) && fit.voice().blocks == vo.blocks,
                   "la veu dins la banda (1-4 kHz): %+.2f dB per sobre; mentre no canta (l'entrada a -60, la porta a -40), res", vo.db);
            CHECK (mixer::recon::voiceOverBand ("Teatre / musical") == 7.0f && mixer::recon::voiceOverBand ("Per defecte (pop-rock)") == 3.0f
                   && std::isnan (mixer::recon::voiceOverBand ("Clàssica (cor i orquestra)")),
                   "el marge de la veu per perfil: el teatre, +7; per defecte, +3; la clàssica, no es mira");
        }
        // L'instrument pel nom de la tira
        CHECK (mixer::recon::keyFromName ("TOM 2") == "tom" && mixer::recon::keyFromName ("Caixa") == "snare" && mixer::recon::keyFromName ("violí") == "violin"
               && mixer::recon::keyFromName ("GTR ACÚS") == "agtr" && mixer::recon::keyFromName ("VEU 1") == "vox" && mixer::recon::keyFromName ("CH 3").empty(),
               "l'instrument pel nom: TOM 2, Caixa, violí, GTR ACÚS, VEU 1 (CH 3: cap)");
    }

    std::printf ("--- Reconèixer què entra (Recon.h) ---\n");
    {
        using namespace mixer::recon;
        // L'espectre: un sinus a 60 Hz, a 1 kHz i a 9 kHz, cadascun a la seva banda
        auto tone = [] (double hz, float amp, double secs, Listener& l, double t0 = 0.0)
        {
            std::vector<float> x ((size_t) (secs * 48000));
            for (size_t i = 0; i < x.size(); ++i) x[i] = amp * (float) std::sin (2.0 * 3.14159265358979 * hz * (t0 + (double) i / 48000.0));
            l.audio (x.data(), (int) x.size(), 48000.0);
        };
        Listener lo, mid, hi;
        tone (60, 0.1f, 3, lo); tone (1000, 0.1f, 3, mid); tone (9000, 0.1f, 3, hi);
        CHECK (lo.bands()[Sub] > 0.8f && mid.bands()[Mid] > 0.8f && hi.bands()[Air] > 0.8f,       // (filtres de 2n ordre: se n'escapa una mica)
               "bandes: 60 Hz %.2f a <100 Hz, 1 kHz %.2f a 400-2k, 9 kHz %.2f a >6k", lo.bands()[Sub], mid.bands()[Mid], hi.bands()[Air]);
        CHECK (near (lo.heardSecs(), 3.0, 0.01) && near (lo.peakDb(), -23.0, 0.3), "ha sonat %.2f s, nivell %.1f dBFS (sinus de 0,1: -23)", lo.heardSecs(), lo.peakDb());
        // Només compten els moments forts: 4 s de veu forta i després 4 s fluixos (la guitarra del costat, per la sang)
        Listener v;
        tone (1000, 0.5f, 4, v); tone (1000, 0.005f, 4, v, 4.0);
        for (double t = 0; t + 1.5 <= 8.0; t += 0.75)
            v.window (t, t + 1.5, t + 1.5 <= 4.0 ? std::vector<std::pair<std::string, float>> { { "speech", 0.9f } }
                                                 : std::vector<std::pair<std::string, float>> { { "plucked_string_instrument", 0.9f }, { "guitar", 0.9f } });
        const auto ve = v.evidence();
        CHECK (decide (ve).key == "speech" && ve.c ("guitar") < 0.3f, "la veu forta mana (%s; guitarra %.2f, dels moments fluixos)", decide (ve).key.c_str(), ve.c ("guitar"));
        // Les etiquetes: la concreta (la que diu l'instrument) abans que la de la família
        auto ev = [] (std::map<std::string, float> c, Bands b, float secs = 10) { Evidence e; e.conf = std::move (c); e.bands = b; e.secs = secs; return e; };
        const Bands flat { 0.05f, 0.4f, 0.4f, 0.1f, 0.05f };
        CHECK (decide (ev ({ { "plucked_string_instrument", 0.82f }, { "guitar", 0.78f }, { "electric_guitar", 0.48f } }, flat)).key == "egtr"
               && decide (ev ({ { "keyboard_musical", 0.4f }, { "piano", 0.33f } }, flat)).key == "piano"
               && decide (ev ({ { "speech", 0.98f } }, flat)).key == "speech",
               "guitarra elèctrica, piano i veu parlada (la concreta, no la família)");
        CHECK (decide (ev ({ { "synthesizer", 0.6f } }, { 0.6f, 0.3f, 0.05f, 0.03f, 0.02f })).key == "synthbass"
               && decide (ev ({ { "synthesizer", 0.6f } }, flat)).key == "synth",
               "un sintetitzador amb l'energia per sota de 100 Hz és un baix");
        CHECK (decide (ev ({ { "acoustic_guitar", 0.5f }, { "bass_guitar", 0.37f } }, { 0.16f, 0.61f, 0.21f, 0.02f, 0.0f })).key == "agtr"
               && decide (ev ({ { "acoustic_guitar", 0.5f }, { "bass_guitar", 0.37f } }, { 0.6f, 0.35f, 0.05f, 0.0f, 0.0f })).key == "bass",
               "una acústica (la caixa, 100-250 Hz) no és un baix; amb l'energia per sota de 100 Hz, sí");
        CHECK (decide (ev ({ { "speech", 0.9f } }, flat, 0.5f)).key.empty() && decide (ev ({ { "speech", 0.2f } }, flat)).key.empty(),
               "poc so o res prou segur: no se sap");
        // La bateria, tots els canals alhora: el multipista d'un concert, a mig concert (3 minuts)
        std::vector<Evidence> kit = {
            ev ({ { "percussion", .45f }, { "drum", .45f }, { "bass_drum", .42f }, { "drum_kit", .33f }, { "snare_drum", .29f } }, { .88f, .12f, 0, 0, 0 }),
            ev ({ { "percussion", .88f }, { "drum", .57f }, { "snare_drum", .56f }, { "drum_kit", .41f }, { "bass_drum", .38f } }, { .05f, .66f, .19f, .04f, .06f }),
            ev ({ { "percussion", .47f }, { "drum", .40f }, { "cymbal", .36f }, { "drum_kit", .34f }, { "snare_drum", .32f }, { "hi_hat", .31f } }, { .04f, .14f, .10f, .08f, .64f }),
            ev ({ { "percussion", .42f }, { "drum", .29f }, { "drum_kit", .23f }, { "snare_drum", .22f } }, { .11f, .69f, .12f, .04f, .04f }),
            ev ({ { "percussion", .35f }, { "drum", .26f }, { "plucked_string_instrument", .25f } }, { .31f, .60f, .07f, .01f, .01f }),
            ev ({ { "percussion", .39f }, { "drum", .32f }, { "plucked_string_instrument", .32f } }, { .15f, .61f, .12f, .03f, .09f }),
            ev ({ { "percussion", .51f }, { "drum", .39f }, { "drum_kit", .32f }, { "snare_drum", .29f } }, { .13f, .55f, .15f, .03f, .14f }),
            ev ({ { "bass_guitar", .91f }, { "plucked_string_instrument", .6f } }, { .65f, .34f, .01f, 0, 0 }),
            ev ({ { "speech", .72f } }, { .02f, .40f, .52f, .05f, .01f }) };
        const auto g = assign (kit);
        std::string got;
        for (const auto& x : g) got += x.key + " ";
        CHECK (got == "kick snare hihat tom tom oh oh bass speech ", "bombo, caixa, charles, dos toms, dos aeris, baix i veu: %s", got.c_str());
        CHECK (decide (kit[1]).key != "snare", "(la caixa sola, sense els altres, no se sap: %s)", decide (kit[1]).key.c_str());
        // Triats a mà (el desplegable): el 4t és la caixa i el baix és un contrabaix; la resta es decideix sense ells, i
        // un que no sona també ho és
        std::vector<std::string> fix (kit.size());
        fix[3] = "snare"; fix[7] = "dbass";
        auto kit2 = kit;
        kit2.push_back (Evidence {});
        fix.push_back ("vox");
        const auto gf = assign (kit2, fix);
        std::string gotF;
        for (const auto& x : gf) gotF += x.key + " ";
        CHECK (gotF == "kick snare hihat snare tom oh oh dbass speech vox " && gf[3].why == "triat" && gf[3].conf == 1.0f && gf[9].why == "triat"
               && gf[1].why != "triat" && assign (kit, std::vector<std::string> (kit.size())).size() == kit.size(),
               "triats a mà: %s", gotF.c_str());
        // Les veus: tres micros que canten (el classificador diu "singing" a tots); la principal, la que ha cantat més (30 s);
        // les altres, veus de cor. Amb la principal triada (o pel nom), totes les altres que canten, de cor
        {
            auto sing = [&] (float secs, float c) { auto e = ev ({ { "singing", c } }, { .02f, .40f, .52f, .05f, .01f }); e.secs = secs; return e; };
            const std::vector<Evidence> voices { sing (12, .8f), sing (30, .7f), sing (14, .9f), ev ({ { "speech", .72f } }, { .02f, .40f, .52f, .05f, .01f }) };
            const auto gv = assign (voices);
            std::vector<std::string> fv (voices.size());
            fv[0] = "vox";
            const auto gl = assign (voices, fv);
            CHECK (gv[1].key == "vox" && gv[0].key == "choir" && gv[2].key == "choir" && gv[0].why == "cors" && gv[3].key == "speech"
                   && gl[0].key == "vox" && gl[1].key == "choir" && gl[2].key == "choir"
                   && std::string (source ("vox")->label) == "Veu principal" && std::string (source ("choir")->label) == "Veus de cor",
                   "veus: la principal, la que ha cantat més (la 2a, 30 s); la 1a i la 3a, de cor; la parlada, a part; amb la 1a triada "
                   "principal, les altres de cor (%s %s %s)", gl[0].key.c_str(), gl[1].key.c_str(), gl[2].key.c_str());
            CHECK (keyFromName ("COR 2") == "choir" && keyFromName ("Cors") == "choir" && keyFromName ("BV") == "choir" && keyFromName ("Veu principal") == "vox"
                   && keyFromName ("VOX") == "vox" && keyFromName ("VEU 1") == "vox",
                   "pel nom: COR 2, Cors i BV, veus de cor; Veu principal, VOX i VEU 1, la principal");
        }
        const auto nm = numbered ({ "TOM", "TOM", "", "VEU", "TOM" });
        CHECK (nm == std::vector<std::string> ({ "TOM 1", "TOM 2", "", "VEU", "TOM 3" }), "noms repetits, numerats: %s, %s, %s", nm[0].c_str(), nm[1].c_str(), nm[4].c_str());
        bool table = true;
        for (const auto& l : labelMap()) table &= std::string (l.key) == "drums" || source (l.key) != nullptr;
        CHECK (table, "cada etiqueta porta a un instrument de la taula");

        // L'EQ de partida. L'espectre fi: un sinus d'1 kHz surt a la banda d'1 kHz (i no n'hi ha fins que hi ha so)
        Listener one;
        const bool none = one.spectrum().empty();
        tone (1000, 0.1f, 2, one);
        const auto sp = one.spectrum();
        int top = 0;
        for (int i = 1; i < (int) sp.size(); ++i) if (sp[(size_t) i] > sp[(size_t) top]) top = i;
        CHECK (none && (int) sp.size() == kSpecBands && std::abs (std::log2 (specFreq (top) / 1000.0)) < 1.0 / 12.0,
               "espectre fi: un sinus d'1 kHz, a la banda de %.0f Hz", specFreq (top));
        // Un espectre que baixa 3 dB per octava, i el mateix amb un bony de 5 dB a una freqüència
        auto spectrum = [] (double bumpHz, float bumpDb)
        {
            std::vector<float> v;
            for (int i = 0; i < kSpecBands; ++i)
            {
                const double o = std::log2 (specFreq (i) / 1000.0), d = bumpHz > 0 ? std::log2 (specFreq (i) / bumpHz) : 99.0;
                v.push_back ((float) (-3.0 * o + bumpDb * std::exp (-0.5 * (d * d) / (0.15 * 0.15))));
            }
            return v;
        };
        auto has = [] (const std::vector<mixer::pq::Band>& eq, double f, double gMin, double gMax, double tolOct = 1.0 / 6.0)
        {
            for (const auto& b : eq) if (std::abs (std::log2 (b.f / f)) <= tolOct && b.g >= gMin && b.g <= gMax) return true;
            return false;
        };
        const auto kickFlat = eqFor ("kick", spectrum (0, 0), 30), kickBox = eqFor ("kick", spectrum (420, 5), 30);
        CHECK (kickFlat.size() == 2 && has (kickFlat, 60, 2.5, 2.5) && has (kickFlat, 4000, 4, 4),
               "bombo sense res que sobresurti: només els realços de la recepta, per kEqBite (+2,5 a 60 Hz, +4 a 4 kHz)");
        CHECK (kickBox.size() == 3 && has (kickBox, 420, -8, -4), "bombo amb un bony de 5 dB a 420 Hz: el tall hi va (abans, -3,5; ara un 30 %% més) (%s)",
               [&] { std::string t; for (const auto& b : kickBox) t += std::to_string ((int) b.f) + " Hz " + std::to_string (b.g).substr (0, 4) + " dB  "; return t; }().c_str());
        const auto kickClick = eqFor ("kick", spectrum (4000, 5), 30);
        CHECK (! has (kickClick, 4000, 0.5, 6), "bombo que ja té el clic (un bony a 4 kHz): no s'hi realça");
        const auto vox = eqFor ("vox", spectrum (3800, 5), 100);
        CHECK (has (vox, 3800, -4, -2) && ! has (vox, 3500, 0.5, 6, 0.5), "veu dura a 3,8 kHz: hi talla i no hi posa la presència");
        bool sorted = true, limits = true;
        for (size_t k = 0; k < vox.size(); ++k)
        {
            sorted &= k == 0 || vox[k - 1].f <= vox[k].f;
            limits &= std::abs (vox[k].g) <= 8.0 && vox[k].f >= 100.0;
        }
        CHECK (sorted && limits && eqFor ("vox", {}, 100).size() == 2 && eqFor ("?", spectrum (420, 5), 30).empty(),
               "ordenada per freqüència, cap moviment de més de 8 dB; sense espectre, només la recepta; sense instrument, res");
        std::vector<bool> valid;
        const auto small = eqFor ("kick", spectrum (420, 3.5f), 30);
        const float smallEx = excess (spectrum (420, 3.5f), 30, valid)[(size_t) std::lround (6.0 * std::log2 (420.0 / 25.0) - 0.5)];
        CHECK (smallEx < 2.0f && has (small, 420, -3.5, -2), "un bony petit (en sobresurt %.1f dB: abans no es tallava) ja es talla, a partir de %.1f dB", smallEx, (double) kMinExcess);
        // La inclinació no sobresurt enlloc, tampoc a les vores (prop del LO CUT i dels 16 kHz)
        const auto slope = excess (spectrum (0, 0), 100, valid);
        float worst = 0.0f;
        for (int i = 0; i < kSpecBands; ++i) if (valid[(size_t) i]) worst = std::max (worst, std::abs (slope[(size_t) i]));
        CHECK (worst < 0.05f, "un espectre inclinat (-3 dB/oct) no sobresurt enlloc, ni a les vores (%.2f dB)", worst);
        // Els realços s'adapten al que se sent: si a la zona hi falta, més (fins a 1,5 vegades); si ja n'hi ha una mica, menys
        auto gainAt = [] (const std::vector<mixer::pq::Band>& eq, double f) { for (const auto& b : eq) if (std::abs (std::log2 (b.f / f)) < 0.1) return b.g; return 0.0; };
        const double clickDip = gainAt (eqFor ("kick", spectrum (4000, -4), 30), 4000), clickSome = gainAt (eqFor ("kick", spectrum (4000, 1.5f), 30), 4000);
        CHECK (clickDip > 4.5 && clickDip <= 6.0 && clickSome > 0.0 && clickSome < 4.0, "el clic del bombo: amb un clot a 4 kHz, %+.1f; amb una mica de clic, %+.1f (sense res, +4)", clickDip, clickSome);

        // L'EQ segons l'estil (el perfil de la mescla): cada perfil en té una, i les receptes són d'instruments que hi són
        bool styles = eqStyles().size() == mixProfiles().size(), keys = true;
        for (const auto& p : mixProfiles()) styles &= eqStyle (p.name) != nullptr;
        for (const auto& st : eqStyles())
            for (const auto& r : st.r)
            {
                keys &= source (r.key) != nullptr && (r.lc == 0 || (r.lc >= 20 && r.lc <= 300));
                for (const auto& m : r.moves) keys &= std::string ("cbhlx").find (m.t) != std::string::npos && (m.t != 'c' || (m.lo < m.hi && m.g < 0));
            }
        CHECK (styles && keys, "una EQ per a cada perfil (%d), amb instruments, LO CUT i moviments que valen", (int) eqStyles().size());
        CHECK (recipe ("kick", "Per defecte (pop-rock)").size() == baseRecipe ("kick").size() && recipe ("kick", "?").size() == baseRecipe ("kick").size()
               && lcFor ("kick") == 30 && lcFor ("kick", "Pop") == 35 && lcFor ("dbass", "Jazz") == 40 && lcFor ("bass") == 30 && lcFor ("egtr", "Reggae") == 250
               && lcFor ("vox") == 125 && lcFor ("snare") == 100 && lcFor ("") == 0,
               "per defecte, les receptes de sempre; el LO CUT, el de l'estil, un terç d'octava més amunt menys al bombo i als baixos "
               "(bombo 30, pop 35; baix 30, contrabaix jazz 40; guitarra reggae 250; veu 125; caixa 100)");
        // El bombo: pop (subgreus a 55 Hz, buidat a 350, clic a 4,5 kHz) i jazz (rodó a 90 Hz, sense clic ni buidat)
        const auto kickPop = eqFor ("kick", spectrum (0, 0), 35, "Pop"), kickJazz = eqFor ("kick", spectrum (0, 0), 35, "Jazz");
        bool jazzHigh = false;
        for (const auto& b : kickJazz) jazzHigh |= b.f > 1000.0 || b.g < 0.0;
        CHECK (has (kickPop, 55, 3, 3.5) && has (kickPop, 350, -3, -2.5) && has (kickPop, 4500, 3.5, 4.5) && has (kickJazz, 90, 2.5, 2.5) && ! jazzHigh,
               "el bombo, pop: subgreus, buidat i clic; jazz: rodó a 90 Hz, res a dalt ni buidat");
        // La resta dels instruments: la recepta de sempre, més suau (clàssica) o amb més aire (pop)
        const double saxDef = gainAt (eqFor ("sax", spectrum (600, 5), 80), 600), saxCla = gainAt (eqFor ("sax", spectrum (600, 5), 80, "Clàssica (cor i orquestra)"), 600);
        const double hhDef = gainAt (eqFor ("hihat", spectrum (0, 0), 250), 10000), hhPop = gainAt (eqFor ("hihat", spectrum (0, 0), 250, "Pop"), 10000);
        CHECK (saxCla > saxDef && saxCla <= -2.0 && hhPop > hhDef, "el saxo a la clàssica talla menys (%+.1f, abans %+.1f); el charles al pop, més aire (%+.1f, abans %+.1f)",
               saxCla, saxDef, hhPop, hhDef);
        // Una prestatgeria de greus (la guitarra rítmica del funk) i un buidat que no es fa si ja hi ha un clot
        const auto funk = eqFor ("egtr", spectrum (0, 0), 130, "Funk / soul");
        bool low = false;
        for (const auto& b : funk) low |= b.shape == mixer::pq::LowShelf && b.f == 250.0 && b.g <= -2.0;
        CHECK (low && ! has (eqFor ("kick", spectrum (350, -4), 35, "Pop"), 350, -6, -0.5), "la guitarra del funk, prima (prestatgeria de greus); el buidat del bombo pop no es fa on ja hi ha un clot");

        // La mescla de partida. La ponderació K: els aguts hi pesen 4 dB més i els greus de sota 50 Hz, menys
        const double k1 = kWeightDb (1000), k10 = kWeightDb (10000), k30 = kWeightDb (30);
        CHECK (near (k1, 0.7, 0.3) && near (k10 - k1, 3.7, 0.5) && k30 < k1 - 2.0, "ponderació K: 1 kHz %+.1f dB, 10 kHz %+.1f, 30 Hz %+.1f", k1, k10, k30);
        CHECK (filterChange (spectrum (0, 0), 0, {}, 48000.0, true) > 0.0 && filterChange (spectrum (0, 0), 0, {}, 48000.0) == 0.0,
               "el que hi afegeix la ponderació K (un espectre que baixa 3 dB per octava: %+.1f dB); sense filtres, el nivell no canvia",
               filterChange (spectrum (0, 0), 0, {}, 48000.0, true));
        // els faders: la veu a -20 LU, el bombo a -18 i la guitarra a -30; on han d'anar: 0, -4 i -7. El que n'ha de pujar més
        // (la guitarra: +23), a 0 dB; la veu, -3 per sota (+20); el bombo, a -9 (+14)
        const auto fd = mixFaders ({ { -20.0, mixTarget ("vox") }, { -18.0, mixTarget ("kick") }, { -30.0, mixTarget ("agtr") } });
        CHECK (fd.size() == 3 && fd[2] == 0.0 && fd[0] == -3.0 && fd[1] == -9.0 && mixTarget ("?") < mixTarget ("agtr"),
               "faders de la mescla: veu %.1f, bombo %.1f, guitarra %.1f (el que n'ha de pujar més, a 0 dB); sense saber què és, més avall", fd[0], fd[1], fd[2]);
        // les prioritats personalitzades: només les canviades, i es desen com a text (claus que no existeixen, fora)
        const MixTargets mt = parseMixTargets ("kick=-2;*=-12;agtr=-3.5;nyan=4;vox=x");
        const auto mtText = mixTargetsText (mt);
        CHECK (mt.size() == 3 && mixTarget ("kick", mt) == -2.0f && mixTarget ("", mt) == -12.0f && mixTarget ("?", mt) == -12.0f
                   && mixTarget ("snare", mt) == mixTarget ("snare") && parseMixTargets (mtText) == mt,
               "prioritats personalitzades: el bombo a -2, el genèric a -12, la caixa la de sempre; es desen com a \"%s\"", mtText.c_str());
        const auto fc = mixFaders ({ { -20.0, mixTarget ("vox", mt) }, { -18.0, mixTarget ("kick", mt) } });
        CHECK (fc[0] == 0.0 && fc[1] == -4.0, "amb el bombo a -2: veu %.1f, bombo %.1f (abans, -6 per sota)", fc[0], fc[1]);
        // els perfils de fàbrica: noms diferents, totes les claus de la taula (cap de mal escrita) i dins dels marges
        {
            bool ok = mixProfiles().size() >= 10 && std::string (mixProfiles().front().targets).empty(), keysOk = true;
            std::set<std::string> seen;
            for (const auto& p : mixProfiles())
            {
                ok &= seen.insert (p.name).second && std::string (p.desc).size() > 10;
                const std::string t = p.targets;
                const size_t entries = t.empty() ? 0 : (size_t) std::count (t.begin(), t.end(), ';') + 1;
                const auto m = parseMixTargets (t);
                keysOk &= m.size() == entries;
                for (const auto& [k, v] : m) ok &= v >= -30.0f && v <= 10.0f;
            }
            const auto rock = parseMixTargets (mixProfile ("Rock")->targets), talk = parseMixTargets (mixProfile ("Xerrada / conferència")->targets);
            ok &= mixTarget ("egtr", rock) > mixTarget ("egtr") && mixTarget ("speech", talk) > mixTarget ("kick", talk) + 15.0f && mixProfile ("?") == nullptr;
            CHECK (ok && keysOk, "%d perfils de fàbrica (Rock, Jazz, Xerrada...): noms diferents, claus bones, de -30 a +10; al Rock, la guitarra elèctrica més amunt", (int) mixProfiles().size());
            // els desats: el nom i la taula, i tornen igual; withoutDefaults treu el que és com a la taula
            const UserProfiles up = { { "Banda d'en Pere", parseMixTargets ("kick=-2;bass=-3") }, { "Concert d'estiu", {} } };
            const auto upText = userProfilesText (up);
            std::string shown = upText;                                            // (per escriure'l: sense el salt ni el tabulador)
            for (char& c : shown) if (c == '\n') c = '/'; else if (c == '\t') c = ':';
            CHECK (parseUserProfiles (upText) == up && withoutDefaults (parseMixTargets ("kick=-4;snare=-2")).size() == 1,
                   "perfils desats: \"%s\" (un per línia) tornen igual; el bombo a -4 (el de la taula) no compta com a canvi", shown.c_str());
        }
        CompPlan mp; mp.ok = true; mp.in = -20.0f; mp.out = -25.0f; mp.gain = 4.0f; mp.shift = -1.0f;
        CHECK (near (mixLevel (mp, 1.0, 3.0, true, true), -17.0, 1e-6) && near (mixLevel (mp, 1.0, 0.0, false, false), -18.0, 1e-6),
               "el volum a la sortida de la tira: amb el COMP i el GAIN, el TRIM nou i la ponderació; sense COMP ni EQ, el d'abans");

        // El TRIM i el COMP de partida. Un to constant de pic -20 dBFS (RMS -23): el TRIM el porta al NIVELL (-12 dBFS de
        // pic: +8 dB); la veu (3:1) en vol treure 5 dB, i el GAIN en torna a deixar els pics com entren
        Listener steady;
        tone (1000, 0.1f, 5, steady);
        const auto pv = compFor ("vox", steady);
        const auto av = compApply (pv, -12.0f, 0.0f);
        CHECK (pv.ok && near (pv.peak, -20.0, 0.2) && near (pv.gr, 5.0, 0.3) && near (pv.gain, 5.0, 0.6) && av.trimAdd == 8.0f && near (av.thr, pv.thr + 8.0, 0.3) && av.miss == 0.0f,
               "to constant de pic %.1f dBFS: TRIM %+.1f; llindar %.1f (amb el TRIM), 3:1, en treu %.1f dB i el GAIN %+.1f en torna els pics", pv.peak, av.trimAdd, av.thr, pv.gr, pv.gain);
        // La mescla amb tota l'escolta: 30 s a RMS -17 i després 60 s a -23. Els últims 60 s, només el fluix; tota l'escolta,
        // la mitjana de l'energia (un terç fort, dos terços fluix: -20). A la sortida del compressor (3:1), menys diferència.
        // Amb menys de 60 s, totes dues igual.
        {
            Listener two;
            tone (1000, 0.2f, 30, two); tone (1000, 0.1f, 60, two, 30.0);
            const auto p2 = compFor ("vox", two);
            const double d = mixLevel (p2, 0.0, 0.0, true, true, true) - mixLevel (p2, 0.0, 0.0, true, true);
            CHECK (p2.ok && near (p2.in, -23.0, 0.3) && near (p2.inAll, -20.0, 0.3) && d > 0.3 && d < 1.5 && pv.inAll == pv.in && pv.outAll == pv.out,
                   "la mescla: els últims 60 s a %.1f dBFS RMS, tota l'escolta a %.1f; després del COMP, %+.1f dB; amb 5 s, igual",
                   p2.in, p2.inAll, d);
        }
        const auto ph = compFor ("hihat", steady);
        CHECK (ph.ok && near (ph.gr, 0.0, 0.05) && near (ph.gain, 0.0, 0.01), "el charles no es comprimeix (llindar %.1f) i el GAIN és 0", ph.thr);
        const auto an = compApply (pv, -12.0f, 0.0f, false);
        CHECK (an.trimAdd == 0.0f && an.trim == 0.0f && near (an.thr, pv.thr, 0.3) && an.gain == pv.gain, "sense tocar el TRIM: el llindar i el GAIN, amb el TRIM d'ara");
        // Si el TRIM (-24..+24) no hi arriba, el que falta
        CompPlan quiet; quiet.ok = true; quiet.thr = -54.0f; quiet.peak = -50.0f; quiet.gain = 3.0f;
        const auto aq = compApply (quiet, -12.0f, 0.0f), aq2 = compApply (quiet, -12.0f, 20.0f);
        CHECK (aq.trim == 24.0f && aq.miss == 14.0f && aq.thr == -30.0f && aq.gain == 3.0f && aq2.trim == 24.0f && aq2.miss == 34.0f,
               "massa fluix (pics a -50): el TRIM a +24 (llindar -54 -> -30) i en falten 14 dB; amb el TRIM ja a +20, en falten 34");
        // El GATE de partida: cops a -12 dBFS de pic (una mica cada segon) i, entremig, sang a -40: el llindar, entre tots dos
        {
            Listener gl;
            for (int sec = 0; sec < 12; ++sec)
            {
                tone (200, 0.25f, 0.3, gl, sec);                                       // (el cop: pic -12)
                tone (2000, 0.01f, 0.7, gl, sec + 0.3);                                // (la sang: pic -40)
            }
            const auto gk = gateFor ("kick", gl), gv = gateFor ("vox", gl), gx = gateFor ("", gl);
            CHECK (gk.ok && gk.ratio == "GATE" && near (gk.hits, -12.0, 0.6) && near (gk.bleed, -40.0, 0.6) && gk.thr > gk.bleed + 3.0f && gk.thr < gk.hits - 6.0f && ! gk.tight,
                   "GATE del bombo: porta, cops a %.1f, sang a %.1f, llindar %.1f", gk.hits, gk.bleed, gk.thr);
            CHECK (gv.ratio == "1:2" && gv.thr < gk.thr && gx.ok && gx.range <= 10.0f, "la veu, un expansor (1:2) més avall (%.1f); sense saber què és, un expansor suau", gv.thr);
            Listener tl;
            for (int sec = 0; sec < 12; ++sec) { tone (200, 0.25f, 0.5, tl, sec); tone (200, 0.15f, 0.5, tl, sec + 0.5); }
            const auto gt = gateFor ("kick", tl);
            CHECK (gt.ok && gt.bleed <= -119.0f && near (gt.thr, gt.hits - 20.0 + 0.45 * 20.0, 0.6),
                   "sense moments fluixos (la sang no es mesura: 20 dB per sota dels cops): llindar %.1f", gt.thr);
            CHECK (! recipe ("").empty() && compFor ("", steady).ok, "sense saber què és: l'EQ i el COMP genèrics");
        }
        // La simulació contra el compressor de debò (el de la WING, al motor): un so amb cops forts i fluixos, el TRIM i el
        // COMP aplicats a una tira: els pics de l'entrada (després del TRIM) al NIVELL, i els de la sortida del compressor
        // (PRE fader), iguals
        {
            std::vector<float> x ((size_t) (8 * 48000));
            uint32_t seed = 7;
            float amp = 0.3f;
            for (size_t i = 0; i < x.size(); ++i)
            {
                if (i % 4800 == 0) { seed = seed * 1664525u + 1013904223u; amp = (seed >> 24) < 150 ? 0.35f * (float) (0.5 + (seed >> 16 & 255) / 512.0) : 0.03f; }
                x[i] = amp * (float) std::sin (2.0 * 3.14159265358979 * 220.0 * (double) i / 48000.0);
            }
            Listener in;
            in.audio (x.data(), (int) x.size(), 48000.0);
            for (const char* key : { "vox", "bass", "kick" })
            {
                const auto p = compFor (key, in);
                const auto ap = compApply (p, -12.0f, 0.0f);
                Model mc; mc.newScene (1);
                const int ch = mainFirst (mc)[1];
                mc.setNumAlone (ch, "trim", ap.trim);
                mc.dynModelOne (ch, "dyn", "COMP");
                mc.setNumAlone (ch, "dyn/thr", ap.thr); mc.setNumAlone (ch, "dyn/ratio", p.ratio); mc.setNumAlone (ch, "dyn/knee", p.knee);
                mc.setNumAlone (ch, "dyn/att", p.att); mc.setNumAlone (ch, "dyn/rel", p.rel); mc.setNumAlone (ch, "dyn/gain", ap.gain);
                mc.setTextAlone (ch, "dyn/det", "RMS"); mc.setFlagAlone (ch, "dyn/auto", false); mc.setFlagAlone (ch, "dyn/on", true);
                mc.setOut (0, ch, TapPre, 0);
                mc.setOut (1, ch, TapInput, 0);
                Engine ec; ec.prepare (48000);
                ec.publish (mc.state());
                Card cc (256, 1, 2);
                Listener out, inT;
                for (size_t b = 0; b + 256 <= x.size(); b += 256)
                {
                    std::copy (x.begin() + (long) b, x.begin() + (long) b + 256, cc.in[0].begin());
                    cc.run (ec);
                    out.audio (cc.out[0].data(), 256, 48000.0);
                    inT.audio (cc.out[1].data(), 256, 48000.0);
                }
                const double pin = inT.peakLevel(), pout = out.peakLevel();
                CHECK (std::abs (pin - -12.0) <= 0.5 && std::abs (pout - pin) <= 0.5,
                       "%s: pics a %.1f, TRIM %+.1f -> entren a %.2f; llindar %.1f, %.1f:1, en treu %.1f dB, GAIN %+.1f -> el compressor de debò en deixa sortir els pics a %.2f",
                       key, p.peak, ap.trim, pin, ap.thr, p.ratio, p.gr, ap.gain, pout);
            }
        }
    }

    std::printf ("--- Solo i monitor (un per control) ---\n");
    // El so d'un monitor: el que el fil d'àudio ha deixat al seu MonRing (L i R de cada mostra)
    auto drain = [] (MonRing& r, std::vector<float>& L, std::vector<float>& R)
    {
        L.clear(); R.clear();
        std::vector<float> b (2 * 4096);
        uint64_t first = 0;
        for (int n; (n = r.read (b.data(), 4096, first)) > 0;)
            for (int i = 0; i < n; ++i) { L.push_back (b[(size_t) (2 * i)]); R.push_back (b[(size_t) (2 * i + 1)]); }
    };
    {
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int main = ids[0], ch1 = ids[1], ch2 = ids[2];
        const int bus = m.addStrip (Kind::Bus, true);              // (va al main)
        m.addSend (ch2, bus, 0.0f, TapPost);
        CHECK (m.monitorSource (m.monitor()) == main && m.getText (kMonitorId, "chTap") == "pre" && m.getText (kMonitorId, "busTap") == "post"
               && m.soloTap (ch1) == TapPre && m.soloTap (bus) == TapPost,
               "escena nova: el monitor escolta el main; el solo dels canals és PFL, el dels busos AFL");
        Engine e; e.prepare (48000);
        Card c (512, 2, 2);
        for (int i = 0; i < c.N; ++i) { c.in[0][(size_t) i] = 0.5f; c.in[1][(size_t) i] = 0.25f; }
        auto ring = std::make_shared<MonRing>();
        std::vector<float> mL, mR;
        float monL = 0, monR = 0;
        auto run = [&] (int blocks = 3)
        {
            auto st = m.state();
            auto mc = m.monitorCfg(); mc.key = 1; mc.out = ring;
            st.mons.push_back (mc);
            e.publish (st); c.run (e, blocks);
            drain (*ring, mL, mR);
            monL = mL.empty() ? -9.0f : mL.back(); monR = mR.empty() ? -9.0f : mR.back();
        };
        run();
        CHECK (c.out[0].back() > 0.1f && near (monL, c.out[0].back(), 1e-6) && near (monR, c.out[1].back(), 1e-6) && mL.size() == 3 * 512,
               "sense cap solo, el monitor = el main (%.4f %.4f), i surt sencer pel seu MonRing", monL, monR);
        m.setNum (ch1, "fdr", -144);
        run();
        const float mainL = c.out[0].back(), mainR = c.out[1].back();
        m.setSolo (ch1, true); run();
        CHECK (near (monL, 0.5, 1e-4) && near (monR, 0.5, 1e-4),
               "SOLO del canal 1 (PFL): se sent amb el fader a baix, igual als dos costats (%.4f %.4f)", monL, monR);
        CHECK (c.out[0].back() == mainL && c.out[1].back() == mainR, "el solo no toca el main");
        m.setSolo (ch2, true); run();
        CHECK (near (monL, 0.75, 1e-4) && m.soloed().size() == 2, "dos solos se sumen (%.4f)", monL);
        m.setFlag (kMonitorId, "excl", true);
        m.setSolo (bus, true); run();
        const double busL = 0.25 * 0.70710678;                     // canal 2 (mono, al centre) -> bus estèreo
        CHECK (m.soloed() == std::vector<int> ({ bus }) && near (monL, busL, 1e-4) && near (monR, busL, 1e-4),
               "EXCLUSIU: el solo del bus apaga els altres; el bus en AFL (%.4f)", monL);
        m.setFlag (kMonitorId, "dim", true); run();
        CHECK (near (monL, busL * 0.1, 1e-5), "DIM: -20 dB (%.5f)", monL);
        m.setFlag (kMonitorId, "dim", false); m.setNum (kMonitorId, "lvl", -6.0206); run();
        CHECK (near (monL, busL * 0.5, 1e-5), "el nivell del monitor (-6 dB: %.4f)", monL);
        m.setNum (kMonitorId, "lvl", 0); m.setNum (bus, "pan", -100); run();
        const float panL = monL, panR = monR;
        m.setFlag (kMonitorId, "mono", true); run();
        CHECK (panR < 1e-6f && near (monL, 0.5 * panL, 1e-5) && near (monR, 0.5 * panL, 1e-5),
               "MONO: (L+R)/2 als dos costats (%.4f %.4f)", monL, monR);
        m.setFlag (kMonitorId, "mono", false); m.setNum (bus, "pan", 0);
        const uint64_t v1 = m.version(), sv1 = m.stateVersion();
        m.clearSolo(); m.setSolo (ch1, true);
        m.setNum (kMonitorId, "lvl", -3); m.setNum (kMonitorId, "lvl", 0);
        CHECK (m.version() == v1 && m.stateVersion() > sv1, "els solos i el monitor no canvien l'escena (no cal desar), però sí que fan un pla nou");
        // treure el solo: rampa a zero en el primer tros (sense clic); el main (la font) és en silenci
        m.setNum (main, "fdr", -144); run();
        m.clearSolo(); run (1);
        CHECK (mL.size() == 512 && mL[0] > 0.45f && mL[(size_t) Engine::kChunk] == 0.0f, "treure el solo: rampa a zero en un tros, sense clic (%.3f -> 0)", mL.empty() ? 0.0f : mL[0]);
        // ni els solos ni el monitor no són del xou; les escenes d'abans en perden el monitor
        m.setSolo (ch1, true);
        Model m2;
        CHECK (m2.load (m.save()) && ! m2.anySolo() && ! m2.getFlag (kMonitorId, "excl") && m.save().find ("\"mon\"") == std::string::npos,
               "ni el solo ni el monitor no es desen al xou");
        {
            std::string old = m.save();
            old.insert (old.find ("\"outs\": [") + 9, "{ \"phys\": 5, \"strip\": -2, \"tap\": \"post\", \"side\": \"L\" }, ");
            old.insert (old.find ('{') + 1, " \"mon\": { \"src\": 3, \"lvl\": -10 },");
            Model m3;
            CHECK (m3.load (old) && m3.findOut (5) == nullptr && m3.save().find ("\"mon\"") == std::string::npos && m3.getNum (kMonitorId, "lvl", 9) == 0,
                   "un xou d'abans: el monitor i les seves sortides a la targeta del motor ja no hi són");
        }
        // els valors d'un altre lloc (la configuració del control), amb els que hi falten
        {
            wing::JValue mine; mine.type = wing::JValue::Object;
            mine.make ("lvl")->setNumber (-12);
            Model m4; m4.newScene (2);
            m4.setMonitor (mine);
            CHECK (m4.getNum (kMonitorId, "lvl", 0) == -12 && m4.getText (kMonitorId, "chTap") == "pre" && m4.monitorSource (m4.monitor()) == mainFirst (m4)[0],
                   "els valors del monitor d'un control (setMonitor), amb els que hi falten");
        }
        m.removeStrip (ch1);
        m.removeStrip (main);
        CHECK (! m.anySolo() && m.monitorSource (m.monitor()) == -1, "esborrar una tira en treu el solo; sense cap main, el monitor no té font");
    }
    {
        // Dos controls: cada un el seu monitor (els seus solos i el seu nivell), alhora; el main no es mou. Un se'n va.
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int ch1 = ids[1], ch2 = ids[2];
        m.setNum (ch1, "fdr", -144); m.setNum (ch2, "fdr", -144);           // (el main, en silenci)
        Engine e; e.prepare (48000);
        Card c (512, 2, 2);
        for (int i = 0; i < c.N; ++i) { c.in[0][(size_t) i] = 0.5f; c.in[1][(size_t) i] = 0.25f; }
        auto ra = std::make_shared<MonRing>(), rb = std::make_shared<MonRing>();
        wing::JValue cfgA = m.monitor(), cfgB = m.monitor();
        cfgB.make ("lvl")->setNumber (-6.0206);
        auto both = [&] (bool withB)
        {
            auto st = m.state();
            auto a = m.monitorCfg ({ ch1 }, cfgA); a.key = 1; a.out = ra;
            st.mons.push_back (a);
            if (withB) { auto b = m.monitorCfg ({ ch2 }, cfgB); b.key = 2; b.out = rb; st.mons.push_back (b); }
            e.publish (st); c.run (e, 3);
        };
        both (true);
        std::vector<float> aL, aR, bL, bR;
        drain (*ra, aL, aR); drain (*rb, bL, bR);
        CHECK (! aL.empty() && ! bL.empty() && near (aL.back(), 0.5, 1e-4) && near (bL.back(), 0.125, 1e-4) && std::abs (c.out[0].back()) < 1e-6f,
               "dos controls: A sent el seu solo (canal 1: %.4f), B el seu (canal 2 a -6 dB: %.4f); el main, res", aL.empty() ? 0.0f : aL.back(), bL.empty() ? 0.0f : bL.back());
        const auto mtA = e.monitorMeters (1), mtB = e.monitorMeters (2);
        CHECK (mtA != nullptr && mtB != nullptr && near (mtA->postL.load(), 0.5, 1e-4) && near (mtB->postL.load(), 0.125, 1e-4), "cada monitor, el seu mesurador");
        both (false);
        drain (*rb, bL, bR);
        CHECK (e.monitorMeters (2) == nullptr && e.monitorMeters (1) != nullptr && bL.empty(), "B se'n va: el seu monitor ja no hi és (ni sona)");
    }
    {
        // latència: el monitor alineat amb el main, i els solos entre ells
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int ch1 = ids[1], ch2 = ids[2];
        auto& ins = *Model::node (m.strip (ch1), "ins");
        wing::JValue slot; slot.type = wing::JValue::Object; slot.make ("type")->setString ("test");
        ins.items.push_back (slot);
        auto fake = std::make_shared<FakeInsert> (100, 1.0f);
        InsertResolver res = [&] (int id, int k, const wing::JValue&) -> std::shared_ptr<InsertProcessor> { return id == ch1 && k == 0 ? fake : nullptr; };
        Engine e; e.prepare (48000);
        Card c (256, 2, 2);
        auto ring = std::make_shared<MonRing>();
        auto publish = [&] { auto st = m.state (res); auto mc = m.monitorCfg(); mc.key = 1; mc.out = ring; st.mons.push_back (mc); e.publish (st); };
        auto peak = [&]
        {
            publish();
            for (int b = 0; b < 4; ++b) c.run (e);                 // (que acabin les rampes i els retards)
            std::vector<float> ml, mr;
            drain (*ring, ml, mr);
            c.in[0][10] = 1.0f; c.in[1][10] = 1.0f;
            std::vector<float> L, M;
            for (int b = 0; b < 2; ++b) { c.run (e); L.insert (L.end(), c.out[0].begin(), c.out[0].end()); c.in[0][10] = c.in[1][10] = 0.0f; }
            drain (*ring, M, mr);
            int pl = 0, pm = 0;
            for (int i = 0; i < (int) L.size(); ++i) if (std::abs (L[(size_t) i]) > std::abs (L[(size_t) pl])) pl = i;
            for (int i = 0; i < (int) M.size(); ++i) if (std::abs (M[(size_t) i]) > std::abs (M[(size_t) pm])) pm = i;
            return std::make_tuple (pl, pm, M.empty() ? 0.0f : M[(size_t) pm]);
        };
        m.setSolo (ch2, true);
        auto [pl, pm, v] = peak();
        CHECK (pl == 110 && pm == 110 && e.latency() == 100, "solo del canal 2 (sense latència): al monitor, alineat amb el main (%d, %d)", pl, pm);
        m.setSolo (ch1, true);
        auto [pl2, pm2, v2] = peak();
        CHECK (pl2 == 110 && pm2 == 110 && near (v2, 2.0, 1e-4) && e.latency() == 100,
               "solos del canal 1 (100 mostres de latència) i 2: arriben junts (pic a %d, %.3f) i el main no canvia de latència", pm2, v2);
        (void) v;
        // el monitor no surt per la targeta del motor: no compta a la seva latència
        m.clearSolo(); m.setSolo (ch1, true);
        m.clearOut (0); m.clearOut (1);
        publish(); c.run (e);
        CHECK (e.latency() == 0, "sense cap sortida, la latència és 0 encara que el monitor escolti una tira amb latència (%d)", e.latency());
    }
    {
        // MonRing: si el lector no hi arriba, el que no hi cap es perd (i es compta); el que s'hi ha posat surt en ordre
        MonRing r (1024);
        std::vector<float> L (700), R (700), b (2 * 2048);
        for (int i = 0; i < 700; ++i) { L[(size_t) i] = (float) i; R[(size_t) i] = (float) -i; }
        r.write (L.data(), R.data(), 700); r.write (L.data(), R.data(), 700);
        uint64_t first = 9;
        const int n = r.read (b.data(), 2048, first);
        CHECK (n == 1024 && first == 0 && r.dropped.load() == 376 && b[2 * 699] == 699.0f && b[2 * 700] == 0.0f && b[2 * 1023 + 1] == -323.0f,
               "MonRing: hi caben 1024, se'n perden 376 (comptats), surten en ordre");
    }

    std::printf ("--- El monitor a l'altra banda de la xarxa (MonitorStream) ---\n");
    {
        // Un sinus d'1 kHz del motor (48 kHz, el seu rellotge un 0,1 % més ràpid: molt més que de debò; sense seguir-lo,
        // en un minut hi hauria 60 ms de diferència) a trossos de 256 que arriben quan arriben (de 0 a 3 ms tard), i la
        // targeta del control a 44,1 kHz amb blocs de 128. Al minut 1, la xarxa s'encalla 60 ms.
        MonitorStream ms;
        const double fsM = 48000.0, fsC = 44100.0, drift = 1.0 + 1000e-6, f = 1000.0;
        std::mt19937 r (5);
        std::vector<float> L (256), R (256), oL (128), oR (128);
        int64_t sent = 0;
        double nextPkt = 0.0, nextRead = 0.0;
        std::vector<double> arrivals;                              // (quan arriba cada tros: en ordre, com amb TCP)
        const double total = 90.0, stallAt = 60.0;
        int dropsBefore = -1;
        double latBefore = 0, latAfter = 0, latEnd = 0, ratioSum = 0;
        int ratioN = 0;
        for (double t = 0.0; t < total;)
        {
            const double pktTime = nextPkt + (double) (r() % 3000) * 1e-6 + (nextPkt >= stallAt && nextPkt < stallAt + 0.06 ? stallAt + 0.06 - nextPkt : 0.0);
            const double arrive = std::max (pktTime, arrivals.empty() ? 0.0 : arrivals.back());
            if (arrive <= nextRead)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const double x = std::sin (2.0 * M_PI * f * (double) (sent + i) / fsM);
                    L[(size_t) i] = (float) (0.5 * x); R[(size_t) i] = (float) (-0.5 * x);
                }
                ms.write (sent, fsM, L.data(), R.data(), 256);
                sent += 256;
                arrivals.push_back (arrive);
                nextPkt += 256.0 / (fsM * drift);
                continue;
            }
            t = nextRead;
            ms.read (oL.data(), oR.data(), 128, fsC);
            nextRead += 128.0 / fsC;
            if (t > 0 && dropsBefore < 0 && t >= stallAt - 0.01) { dropsBefore = ms.dropouts(); latBefore = ms.latencyMs(); }
            if (t >= stallAt + 5.0 && latAfter == 0) latAfter = ms.latencyMs();
            if (t >= 20.0 && t < stallAt) { ratioSum += ms.ratio(); ++ratioN; }
            latEnd = ms.latencyMs();
        }
        const double meanRatio = ratioSum / std::max (1, ratioN), trueRatio = fsM * drift / fsC;
        CHECK (dropsBefore == 0, "rellotges diferents (0,1 %%) i freqüències diferents (48 -> 44,1 kHz), la xarxa amb 3 ms de joc: cap tall (%d)", dropsBefore);
        CHECK (ms.dropouts() == dropsBefore + 1 && latAfter > latBefore, "la xarxa s'encalla 60 ms: un tall, i el coixí es fa més gran (%.1f -> %.1f ms)", latBefore, latAfter);
        CHECK (latEnd < latAfter && latEnd >= MonitorStream::kMinMs, "després es torna a fer petit, sense cap més tall (%.1f ms al final)", latEnd);
        CHECK (std::abs (meanRatio / trueRatio - 1.0) < 2e-4, "segueix el rellotge del motor (de 20 a 60 s, %.0f ppm de diferència; mentre el coixí s'encongeix, va una mica més de pressa)",
               1e6 * (meanRatio / trueRatio - 1.0));
    }
    {
        // El so que en surt: net (sense salts) i al seu nivell, a la mateixa freqüència (sense remostrejar res de debò)
        MonitorStream ms;
        const double fs = 48000.0, f = 997.0;
        std::vector<float> L (256), R (256), oL (256), oR (256), got;
        int64_t sent = 0;
        for (int k = 0; k < 2000; ++k)
        {
            for (int i = 0; i < 256; ++i) { const float x = (float) (0.5 * std::sin (2.0 * M_PI * f * (double) (sent + i) / fs)); L[(size_t) i] = x; R[(size_t) i] = 0.25f * x; }
            ms.write (sent, fs, L.data(), R.data(), 256);
            sent += 256;
            ms.read (oL.data(), oR.data(), 256, fs);
            if (k >= 1000) got.insert (got.end(), oL.begin(), oL.end());
        }
        double maxD2 = 0, peak = 0;
        for (size_t i = 1; i + 1 < got.size(); ++i) { maxD2 = std::max (maxD2, (double) std::abs (got[i + 1] - 2 * got[i] + got[i - 1])); peak = std::max (peak, (double) std::abs (got[i])); }
        const double ideal = 0.5 * std::pow (2.0 * M_PI * f / fs, 2.0);
        CHECK (ms.dropouts() == 0 && near (peak, 0.5, 0.01) && maxD2 < ideal * 1.05, "net: cap tall, pic %.4f, cap salt (%.5f; un sinus pur %.5f)", peak, maxD2, ideal);
        // un salt endavant (el motor n'ha llençat): s'amaga, i continua
        ms.write (sent + 1000, fs, L.data(), R.data(), 256);
        CHECK (ms.gapCount() == 1, "un salt endavant de 1000 mostres: s'amaga (el so d'abans, apagant-se)");
    }
    {
        // Per UDP: trossos de 128; se'n perd un de cada 40, un arriba tard (després del següent) i un arriba dues vegades.
        // Els forats s'amaguen amb el so d'abans: cap salt gran (amb silenci, el salt seria de fins a tot el pic, 0,5)
        MonitorStream ms;
        const double fs = 48000.0, f = 440.0;
        std::vector<float> L (128), R (128), oL (128), oR (128), got, heldL (128), heldR (128);
        int64_t sent = 0;
        int lostN = 0;
        auto fill = [&] (std::vector<float>& l, std::vector<float>& r, int64_t at)
        {
            for (int i = 0; i < 128; ++i) { const float x = (float) (0.5 * std::sin (2.0 * M_PI * f * (double) (at + i) / fs)); l[(size_t) i] = x; r[(size_t) i] = -x; }
        };
        for (int k = 0; k < 4000; ++k)
        {
            fill (L, R, sent);
            if (k > 500 && k % 40 == 7) ++lostN;
            else if (k == 2000) { heldL = L; heldR = R; }                       // (aquest arriba tard)
            else
            {
                ms.write (sent, fs, L.data(), R.data(), 128);
                if (k == 2001) ms.write (sent - 128, fs, heldL.data(), heldR.data(), 128);
                if (k == 3000) ms.write (sent, fs, L.data(), R.data(), 128);
            }
            sent += 128;
            ms.read (oL.data(), oR.data(), 128, fs);
            if (k >= 400) got.insert (got.end(), oL.begin(), oL.end());
        }
        double maxD1 = 0;
        for (size_t i = 1; i < got.size(); ++i) maxD1 = std::max (maxD1, (double) std::abs (got[i] - got[i - 1]));
        const double clean = 0.5 * 2.0 * M_PI * f / fs;
        CHECK (ms.gapCount() == lostN + 1 && ms.lateCount() == 2 && ms.dropouts() == 0,
               "%d trossos perduts i un de tard: %d forats amagats, 2 de tard o repetits llençats, cap tall", lostN, ms.gapCount());
        CHECK (maxD1 < 0.1, "on falten, cap salt gran (%.3f; el sinus sol, %.3f; amb silenci, fins a 0,5)", maxD1, clean);
    }

    std::printf ("--- fxkit: cada efecte com un plugin ---\n");
    {
        // La descripció: tots els models de la WING, també pels àlies; els paràmetres de cada un
        const auto& cat = fxkit::catalog();
        int geqBands = 0, hybrids = 0;
        if (const auto* g = fxkit::find ("GEQ")) geqBands = (int) g->params.size();
        for (const auto& i : cat) for (const auto& p : i.params) if (p.type == fxkit::Param::Hybrid) ++hybrids;
        int circuits = 0;
        for (const auto& i : cat) if (i.circuit != 0) ++circuits;
        CHECK (cat.size() == wing::fxLibrary().size() + (size_t) circuits && circuits == 4 && fxkit::find ("STDL") == fxkit::find ("ST-DL")
               && fxkit::find ("ST-DL") != nullptr && fxkit::find ("RACKAMP")->circuit == 0 && fxkit::find ("NO-HI-ES") == nullptr && geqBands == 31,
               "catàleg: %d efectes (els %d de la WING i %d circuits de fxkit); ST-DL per l'àlies; el GEQ amb les 31 bandes (%d); %d paràmetres número-o-opció",
               (int) cat.size(), (int) wing::fxLibrary().size(), circuits, geqBands, hybrids);
        // L'estat per defecte de cada un sona (si s'emula) i té totes les claus
        std::string noSound, missing;
        for (const auto& i : cat)
        {
            const wing::JValue st = fxkit::defaultState (i.code);
            if (i.emulated && fxkit::configOf (st).type < 0) noSound += " " + i.code;
            for (const auto& p : i.params) if (st.child (p.key) == nullptr) { missing += " " + i.code + "/" + p.key; break; }
        }
        CHECK (noSound.empty() && missing.empty(), "l'estat per defecte de cada efecte: els que s'emulen sonen (cap que no:%s), cap clau que falti (%s)",
               noSound.empty() ? " cap" : noSound.c_str(), missing.empty() ? "cap" : missing.c_str());
        // La unitat: un ST-DL a 10 ms, en un sol bloc de 2000 mostres (més gran que kBlock: el fa a trossos)
        fxkit::Unit u (48000);
        wing::JValue st = fxkit::defaultState ("ST-DL");
        st.child ("time")->setNumber (10); st.child ("feed")->setNumber (0);
        u.setState (st);
        std::vector<float> L (2000, 0.0f), R (2000, 0.0f);
        L[5] = R[5] = 1.0f;
        u.process (L.data(), R.data(), (int) L.size());
        int first = -1; for (int i = 0; i < (int) L.size(); ++i) if (std::abs (L[(size_t) i]) > 0.02f) { first = i; break; }
        const float in = fxkit::Meters::take (u.meters.inL), out = fxkit::Meters::take (u.meters.outL);
        CHECK (first >= 480 && first <= 500 && in > 0.99f && out > 0.02f && fxkit::Meters::take (u.meters.inL) == 0.0f,
               "Unit ST-DL a 10 ms en un bloc de 2000: l'impuls surt a la mostra %d (5 + 480); mesuradors IN %.2f OUT %.2f", first, in, out);
        // Mono: rep el mateix als dos costats i en torna la mitjana
        std::vector<float> M (600, 0.0f); M[5] = 1.0f;
        u.process (M.data(), nullptr, (int) M.size());
        int firstM = -1; for (int i = 0; i < (int) M.size(); ++i) if (std::abs (M[(size_t) i]) > 0.02f) { firstM = i; break; }
        CHECK (firstM >= 480 && firstM <= 500, "Unit en una tira mono: l'impuls surt a la mostra %d", firstM);
        // SOLO del Combinator: només sona la banda triada (un greu de 60 Hz amb SOLO a la banda 5, la dels aguts: gairebé res)
        auto cmbPeak = [] (int solo)
        {
            fxkit::Unit c (48000);
            c.setState (fxkit::defaultState ("C5-CMB"));
            c.setSolo (solo);
            float pk = 0.0f;
            std::vector<float> a (256), b (256);
            for (int blk = 0; blk < 40; ++blk)
            {
                for (int i = 0; i < 256; ++i) a[(size_t) i] = b[(size_t) i] = 0.3f * (float) std::sin (2.0 * 3.14159265358979 * 60.0 * (blk * 256 + i) / 48000.0);
                c.process (a.data(), b.data(), 256);
                if (blk >= 20) for (float v : a) pk = std::max (pk, std::abs (v));
            }
            return pk;
        };
        const float all = cmbPeak (0), high = cmbPeak (5), low = cmbPeak (1);
        CHECK (all > 0.2f && low > 0.2f && high < 0.03f, "C5-CMB amb un greu de 60 Hz: sense SOLO %.3f, SOLO banda 1 %.3f, SOLO banda 5 %.4f", all, low, high);
        // Canviar de model un insert (Model::setFxModel): valors per defecte del nou; es queden l'ON, l'uid i el MIX
        Model m; m.newScene (1);
        const int ch = mainFirst (m)[1];
        m.addFxInsert (ch, "fx-a", "HALL");
        m.setNum (ch, "ins/0/fxmix", 40); m.setFlag (ch, "ins/0/on", false);
        const bool ok = m.setFxModel (ch, 0, "ST-DL");
        CHECK (ok && m.getText (ch, "ins/0/mdl") == "ST-DL" && m.getText (ch, "ins/0/uid") == "fx-a" && ! m.getFlag (ch, "ins/0/on")
               && m.getNum (ch, "ins/0/fxmix", 0) == 40 && m.getNum (ch, "ins/0/time", 0) == 333 && ! m.has (ch, "ins/0/decay")
               && ! m.setFxModel (ch, 0, "NO-HI-ES"),
               "canviar un HALL per un ST-DL: els valors del ST-DL, sense els del HALL; ON, uid i MIX es queden");
    }

    std::printf ("--- PSA-1 (circuit): la SansAmp PSA-1 de l'esquema (fxkit/circuits) ---\n");
    {
        // un to de f Hz a lvl dBFS per la unitat (estat st): guany (dB) i THD (%, harmònics 2-5), com sansamp_psa1.py
        auto measure = [] (const wing::JValue& st, double f, double lvl, double& g, double& thd, bool stereo = false)
        {
            const double fs = 48000.0;
            fxkit::Unit u (fs);
            u.setState (st);
            const int n = 24000, m = 9600, lat = u.latency();
            std::vector<float> x ((size_t) n), L ((size_t) n), R ((size_t) n);
            for (int i = 0; i < n; ++i) x[(size_t) i] = L[(size_t) i] = R[(size_t) i] = (float) (std::pow (10.0, lvl / 20.0) * std::sin (2 * M_PI * f * i / fs));
            u.process (L.data(), stereo ? R.data() : nullptr, n);
            auto mag = [&] (const std::vector<float>& sg, double ff, int off)
            {
                std::complex<double> a = 0;
                for (int i = 0; i < m; ++i) a += (double) sg[(size_t) (i + off)] * (0.5 - 0.5 * std::cos (2 * M_PI * i / (m - 1))) * std::exp (std::complex<double> (0, -2 * M_PI * ff * i / fs));
                return std::abs (a);
            };
            const double fx = mag (x, f, n - m - lat), fy = mag (L, f, n - m);
            g = 20 * std::log10 (fy / fx);
            double h = 0; for (int k = 2; k <= 5; ++k) h += std::pow (mag (L, f * k, n - m), 2);
            thd = 100 * std::sqrt (h) / fy;
            return ! stereo || std::equal (L.begin(), L.end(), R.begin());
        };
        const fxkit::Info* inf = fxkit::find ("PSA1-C");
        const auto& cat = fxkit::catalog();
        int at = -1, rack = -1;
        for (int i = 0; i < (int) cat.size(); ++i) { if (cat[(size_t) i].code == "PSA1-C") at = i; if (cat[(size_t) i].code == "RACKAMP") rack = i; }
        bool sameKeys = inf != nullptr;
        if (inf != nullptr) for (const auto& p : inf->params) sameKeys = sameKeys && p.key != "cab";
        CHECK (inf != nullptr && inf->circuit == fxkit::kCircuitPsa1 && inf->family == "AMP" && at == rack + 1 && sameKeys
               && inf->params.size() == fxkit::find ("RACKAMP")->params.size() - 1,
               "PSA-1 (circuit) al catàleg: després del RACKAMP, amb les seves claus (menys CABINET: la PSA-1 no en té)");
        const wing::JValue st = fxkit::defaultState ("PSA1-C");
        fxkit::Unit u (48000.0); u.setState (st);
        CHECK (fxkit::circuitOf (fxkit::configOf (st)) == fxkit::kCircuitPsa1 && u.latency() == 31
               && fxkit::circuit::Psa1Circuit::latencyFor (96000.0) == 63 && fxkit::circuit::Psa1Circuit::latencyFor (192000.0) == 0,
               "sona amb el circuit (latència: 31 mostres a 48 kHz, 63 a 96 kHz, 0 a 192 kHz)");
        // Igual que el model de Python (psa1/sansamp_psa1.py), a 48 kHz. Referències: guany (dB) i THD (%)
        struct Ref { const char* what; std::vector<std::pair<const char*, double>> knobs; double f, lvl, g, thd; };
        const std::vector<Ref> refs = {
            { "a les 12", {}, 1000, -40, 0.39, 0.0 }, { "a les 12", {}, 1000, -18, 0.38, 0.2 }, { "a les 12", {}, 1000, 0, -11.49, 66.7 },
            { "a les 12", {}, 100, -40, 0.30, 0.0 }, { "a les 12", {}, 3000, -40, -5.66, 0.0 }, { "a les 12", {}, 8000, -40, -49.19, -1 },
            { "PRE i DRIVE a 10", { { "pre", 10 }, { "drive", 10 } }, 1000, -40, 28.57, 71.7 },
            { "PRE i DRIVE a 10", { { "pre", 10 }, { "drive", 10 } }, 1000, -18, 6.57, 72.2 },
            { "PRE i DRIVE a 10", { { "pre", 10 }, { "drive", 10 } }, 100, -40, 34.19, 1.5 },
            { "net", { { "crunch", 0 }, { "drive", 0 }, { "out", 10 } }, 1000, -40, 5.39, 0.0 },
            { "net", { { "crunch", 0 }, { "drive", 0 }, { "out", 10 } }, 1000, 0, -5.61, 79.6 },
            { "net", { { "crunch", 0 }, { "drive", 0 }, { "out", 10 } }, 100, -40, 9.49, 0.0 },
            { "net", { { "crunch", 0 }, { "drive", 0 }, { "out", 10 } }, 3000, -40, -0.41, 0.0 },
            { "LOW 0, HIGH 10", { { "crunch", 0 }, { "drive", 0 }, { "out", 10 }, { "leq", 0 }, { "heq", 10 } }, 100, -40, 5.72, 0.0 },
            { "LOW 0, HIGH 10", { { "crunch", 0 }, { "drive", 0 }, { "out", 10 }, { "leq", 0 }, { "heq", 10 } }, 3000, -40, 10.34, 0.0 },
            { "LOW 0, HIGH 10", { { "crunch", 0 }, { "drive", 0 }, { "out", 10 }, { "leq", 0 }, { "heq", 10 } }, 8000, -40, -24.05, -1 },
        };
        double worstG = 0, worstT = 0;
        std::string worst;
        for (const auto& r : refs)
        {
            wing::JValue s2 = st;
            for (const auto& [k, v] : r.knobs) s2.make (k)->setNumber (v);
            double g, t;
            measure (s2, r.f, r.lvl, g, t);
            const double dt = r.thd < 0 ? 0.0 : std::abs (t - r.thd);
            if (std::abs (g - r.g) > worstG) { worstG = std::abs (g - r.g); worst = std::string (r.what) + " " + std::to_string ((int) r.f) + " Hz " + std::to_string ((int) r.lvl) + " dBFS"; }
            worstT = std::max (worstT, dt);
        }
        CHECK (worstG < 0.5 && worstT < 3.0, "igual que el model de Python (16 mesures: guany i THD): com a molt %.2f dB (%s) i %.1f punts de THD",
               worstG, worst.c_str(), worstT);
        double gm, tm, gs, ts;
        const bool same = measure (st, 1000, -18, gs, ts, true);
        measure (st, 1000, -18, gm, tm);
        CHECK (same && std::abs (gm - gs) < 1e-6, "estèreo: L = R, i igual que en mono");
        // el MIX a 0: el sec, amb el mateix retard que el circuit (per al mesclador, que el compensa)
        wing::JValue dry = st; dry.make ("fxmix")->setNumber (0);
        fxkit::Unit ud (48000.0); ud.setState (dry);
        std::vector<float> imp (256, 0.0f); imp[10] = 1.0f;
        ud.process (imp.data(), nullptr, 256);
        int pk = -1; for (int i = 0; i < 256; ++i) if (imp[(size_t) i] == 1.0f) pk = i;
        CHECK (pk == 10 + ud.latency(), "MIX a 0: el sec surt amb el retard del circuit (a la mostra %d)", pk);
        // El RACKAMP: la mateixa PSA-1 amb els valors ajustats a l'AP SansAmp Rack (el plugin de Tech 21)
        {
            wing::JValue ra = fxkit::defaultState ("RACKAMP");
            fxkit::Unit urk (48000.0); urk.setState (ra);
            double g60, t60, g18, t18, gc, tc, g0, t0, gnc, tnc;
            measure (ra, 1000, -60, g60, t60); measure (ra, 1000, -18, g18, t18);
            wing::JValue nc = ra; nc.make ("cab")->setBool (false);
            measure (nc, 1000, -60, gnc, tnc);
            wing::JValue cl = ra; cl.make ("drive")->setNumber (0); cl.make ("crunch")->setNumber (0); cl.make ("out")->setNumber (10);
            measure (cl, 1000, -30, gc, tc); measure (cl, 1000, 0, g0, t0);
            double r100, r8k; measure (cl, 125, -30, r100, tc); measure (cl, 8000, -30, r8k, tc); measure (cl, 1000, -30, gc, tc);
            CHECK (fxkit::circuitOf (fxkit::configOf (ra)) == fxkit::kCircuitRackAmp && urk.latency() == 31
                   && std::abs (g60 - 20.5) < 1.5 && std::abs (g18 + 1.9) < 1.0 && t18 > 45 && t18 < 65
                   && std::abs (gc + 4.5) < 1.0 && std::abs (g0 + 14.0) < 1.0 && t0 > 40 && t0 < 60
                   && std::abs ((r100 - gc) - 8.6) < 1.5 && std::abs ((r8k - gc) + 20.1) < 3.0 && std::abs (gnc - g60) > 1.0,
                   "RACKAMP com l'AP SansAmp Rack: a les 12, %.1f dB amb poc senyal i %.1f dB, %.0f %% a -18 dBFS (plugin 20,5; -1,9, 58 %%); net, %.1f dB "
                   "i, a 0 dBFS, %.1f dB, %.0f %% (-4,5; -14,0, 52 %%); greus %+.1f, 8 kHz %+.1f (plugin +8,6, -20,1); CABINET canvia el so",
                   g60, g18, t18, gc, g0, t0, r100 - gc, r8k - gc);
        }
        // a un insert del canal
        Model m; m.newScene (1);
        const int ch = mainFirst (m)[1];
        CHECK (m.addFxInsert (ch, "psa", "PSA1-C") == 0 && m.getText (ch, "ins/0/mdl") == "PSA1-C" && m.getText (ch, "ins/0/name") == "PSA-1 (circuit)"
               && m.getNum (ch, "ins/0/drive", 0) == 5 && ! m.has (ch, "ins/0/cab") && m.setFxModel (ch, 0, "RACKAMP") && m.has (ch, "ins/0/cab")
               && m.setFxModel (ch, 0, "PSA1-C"), "a un insert: PSA1-C amb els seus valors; canviar-lo a RACKAMP i tornar");
        // temps de càlcul (informatiu)
        fxkit::Unit ut (48000.0); ut.setState (st);
        std::vector<float> tl (48000), tr (48000);
        for (size_t i = 0; i < tl.size(); ++i) tl[i] = tr[i] = 0.1f * (float) std::sin ((double) i * 0.13);
        const auto t1 = std::chrono::steady_clock::now();
        ut.process (tl.data(), tr.data(), 48000);
        std::printf ("       PSA-1 (circuit) estèreo a 48 kHz: %.1f %% d'un nucli\n", 100.0 * std::chrono::duration<double> (std::chrono::steady_clock::now() - t1).count());
    }

    std::printf ("--- Wave Designer i Transient Designer (circuit): fxkit/dyn ---\n");
    {
        // el guany (dB) als ms t d'un so que comença a la mostra 'on': el pic de la sortida / el de l'entrada en una
        // finestra d'un període (w mostres) centrada a t
        auto gainAt = [] (const std::vector<float>& x, const std::vector<float>& y, int on, double ms, int w)
        {
            const int c = on + (int) (ms * 48.0);
            float px = 1e-9f, py = 1e-9f;
            for (int i = std::max (on, c - w / 2); i < c + w / 2; ++i) { px = std::max (px, std::abs (x[(size_t) i])); py = std::max (py, std::abs (y[(size_t) i])); }
            return 20.0 * std::log10 (py / px);
        };
        auto run = [] (const char* mdl, double att, double sus, const std::vector<float>& x)
        {
            wing::JValue st; st.type = wing::JValue::Object;
            st.make ("mdl")->setString (mdl); st.make ("att")->setNumber (att); st.make ("sust")->setNumber (sus);
            fxkit::dyn::Unit u; u.configure (fxkit::dyn::cfgOf (&st), 48000.0);
            std::vector<float> y = x;
            for (size_t i = 0; i < y.size(); i += 256) u.process (y.data() + i, nullptr, (int) std::min<size_t> (256, y.size() - i));
            return y;
        };
        // una ràfega d'1 kHz a -18 dBFS després de 0,4 s de silenci, i un cop (150 Hz que s'apaga amb tau 60 ms) a -12 dBFS
        const int on = 19200;
        std::vector<float> burst ((size_t) (on + 24000), 0.0f), hit ((size_t) (on + 24000), 0.0f);
        for (int i = on; i < (int) burst.size(); ++i)
        {
            const double t = (i - on) / 48000.0;
            burst[(size_t) i] = (float) (0.1259 * std::sin (2 * M_PI * 1000.0 * t));
            hit[(size_t) i] = (float) (0.2512 * std::sin (2 * M_PI * 150.0 * t) * std::exp (-t / 0.06));
        }
        // Wave Designer contra el Smack Attack (Waves; fxkit/dyn/wave): el guany en el temps
        const auto a100 = run ("WAVE", 100, 0, burst), am100 = run ("WAVE", -100, 0, burst), a50 = run ("WAVE", 50, 0, burst);
        const double g1 = gainAt (burst, a100, on, 1, 48), g5 = gainAt (burst, a100, on, 5, 48), g20 = gainAt (burst, a100, on, 20, 48), gss = gainAt (burst, a100, on, 400, 48);
        const double n5 = gainAt (burst, am100, on, 5, 48), n35 = gainAt (burst, am100, on, 35, 48), h1 = gainAt (burst, a50, on, 1, 48);
        CHECK (std::abs (g1 - 22.0) < 3 && std::abs (g5 - 10.2) < 2 && std::abs (g20 - 3.5) < 1.5 && std::abs (gss - 1.5) < 0.6
               && std::abs (n5 + 24.0) < 2 && std::abs (n35 + 2.3) < 3 && std::abs (h1 - 12.0) < 1.5,
               "WAVE, ATTACK +100: %.1f / %.1f / %.1f dB a 1 / 5 / 20 ms, %.1f estable (Smack: 22 / 10,2 / 3,5, 1,5); -100: %.1f a 5 ms, %.1f a 35 ms "
               "(-24, -2,3); +50: %.1f al principi (12)", g1, g5, g20, gss, n5, n35, h1);
        const auto s100 = run ("WAVE", 0, 100, hit), sm100 = run ("WAVE", 0, -100, hit), s0 = run ("WAVE", 0, 0, hit);
        const double sp = gainAt (hit, s100, on, 150, 320), sn = gainAt (hit, sm100, on, 150, 320), z = gainAt (hit, s0, on, 150, 320);
        const double sb = gainAt (burst, run ("WAVE", 0, 100, burst), on, 300, 48);
        CHECK (std::abs (sp - 14.8) < 3 && std::abs (sn + 21.8) < 3.5 && std::abs (z) < 0.05 && std::abs (sb) < 0.3,
               "WAVE, SUSTAIN als 150 ms d'un cop: +100 %.1f dB, -100 %.1f dB (Smack: +14,8, -21,8); a 0, %.2f; amb un so estable, %.2f", sp, sn, z, sb);
        // Transient Designer (circuit): igual que l'original del David (spl transient designer.cpp), mostra a mostra
        float worst = 0.0f;
        for (float a : { -1.0f, 0.0f, 0.6f, 1.0f })
            for (float s : { -1.0f, 0.0f, 1.0f })
            {
                RealisticTransientDesigner o; o.attack = a; o.sustain = s; o.prepare (48000.0f);
                wing::JValue st; st.type = wing::JValue::Object;
                st.make ("mdl")->setString ("SPLTD-C"); st.make ("att")->setNumber (a * 100); st.make ("sust")->setNumber (s * 100);
                fxkit::dyn::Unit u; u.configure (fxkit::dyn::cfgOf (&st), 48000.0);
                std::vector<float> y = hit;
                u.process (y.data(), nullptr, (int) y.size());
                for (size_t i = 0; i < y.size(); ++i) worst = std::max (worst, std::abs (y[i] - o.process (hit[i])));
            }
        const auto t100 = run ("SPLTD-C", 100, 0, burst);
        const double t35 = gainAt (burst, t100, on, 35, 48);
        CHECK (worst == 0.0f && std::abs (t35 - 8.4) < 1.0,
               "Transient Designer (circuit): igual que l'original mostra a mostra (12 ajustos; diferència %g); ATTACK +100 a -18 dBFS: %.1f dB als 35 ms (l'original: 8,4)",
               (double) worst, t35);
        // al canal: els models, al desplegable de dinàmica, i que sonen al lloc COMP
        Model m; m.newScene (1);
        const int ch = mainFirst (m)[1];
        m.setDynModel (ch, "dyn", "SPLTD-C");
        const bool tdOk = m.getText (ch, "dyn/mdl") == "SPLTD-C" && m.has (ch, "dyn/att") && m.has (ch, "dyn/sust") && m.has (ch, "dyn/g");
        m.setDynModel (ch, "dyn", "WAVE"); m.setNum (ch, "dyn/att", 100); m.setFlag (ch, "dyn/on", true);
        const auto st = m.state();
        const auto& sc = st.strips[(size_t) m.indexOf (ch)].dyn;
        Engine e; e.prepare (48000); e.publish (st);
        Card c (480, 2, 2);
        double first = 0.0, later = 0.0;
        for (int b2 = 0; b2 < 60; ++b2)
        {
            for (int i = 0; i < c.N; ++i) c.in[0][(size_t) i] = b2 >= 40 ? (float) (0.1 * std::sin (2 * M_PI * 1000.0 * (b2 * c.N + i) / 48000.0)) : 0.0f;
            c.run (e);
            double pk = 0; for (float v : c.out[0]) pk = std::max (pk, (double) std::abs (v));
            if (b2 == 40) first = pk;
            if (b2 == 59) later = pk;
        }
        // Els circuits de dinàmica (LA-2A, 1176, Transient Designer) també com a efectes (insert)
        {
            const fxkit::Info* la = fxkit::find ("LA2A-C"), * fet = fxkit::find ("1176-C"), * td = fxkit::find ("SPLTD-C");
            bool noMix = la != nullptr && fet != nullptr && td != nullptr;
            if (noMix) for (const auto* i : { la, fet, td }) for (const auto& p : i->params) noMix = noMix && p.key != "mix";
            // LA-2A: un to fort comprimeix (i la barra de reducció ho diu); 1176: la latència del circuit i el sec alineat
            wing::JValue sl = fxkit::defaultState ("LA2A-C"); sl.make ("peak")->setNumber (70);
            fxkit::Unit ul (48000.0); ul.setState (sl);
            std::vector<float> loud (48000);
            for (size_t i = 0; i < loud.size(); ++i) loud[i] = (float) (0.5 * std::sin (2 * M_PI * 1000.0 * (double) i / 48000.0));
            std::vector<float> lo = loud;
            ul.process (lo.data(), nullptr, (int) lo.size());
            const float laGr = fxkit::Meters::take (ul.meters.gr);
            wing::JValue sf = fxkit::defaultState ("1176-C"); sf.make ("fxmix")->setNumber (0);
            fxkit::Unit uf (48000.0); uf.setState (sf);
            std::vector<float> imp (256, 0.0f); imp[10] = 1.0f;
            uf.process (imp.data(), nullptr, 256);
            int pk = -1; for (int i = 0; i < 256; ++i) if (imp[(size_t) i] == 1.0f) pk = i;
            // Transient Designer: igual com a insert que al lloc de dinàmica
            wing::JValue stt = fxkit::defaultState ("SPLTD-C"); stt.make ("att")->setNumber (100);
            fxkit::Unit ut2 (48000.0); ut2.setState (stt);
            std::vector<float> ya = burst, yb = burst;
            ut2.process (ya.data(), nullptr, (int) ya.size());
            wing::JValue dst; dst.type = wing::JValue::Object; dst.make ("mdl")->setString ("SPLTD-C"); dst.make ("att")->setNumber (100);
            fxkit::dyn::Unit du; du.configure (fxkit::dyn::cfgOf (&dst), 48000.0);
            for (size_t i = 0; i < yb.size(); i += 256) du.process (yb.data() + i, nullptr, (int) std::min<size_t> (256, yb.size() - i));
            float diff = 0.0f; for (size_t i = 0; i < ya.size(); ++i) diff = std::max (diff, std::abs (ya[i] - yb[i]));
            Model mi; mi.newScene (1);
            const int ci = mainFirst (mi)[1];
            const bool ins = mi.addFxInsert (ci, "la", "LA2A-C") == 0 && mi.getText (ci, "ins/0/name") == "LA-2A (circuit)" && mi.has (ci, "ins/0/peak");
            CHECK (noMix && la->family == "DYN" && laGr > 1.0f && uf.latency() == wing::Fet1176Circuit::kLatency && pk == 10 + uf.latency()
                   && diff < 1e-6f && ins,
                   "circuits com a efectes: LA-2A (reducció %.1f dB), 1176 (latència %d, el sec alineat), Transient Designer (igual que al lloc de dinàmica); "
                   "sense \"mix\" (el MIX és el de l'efecte); a un insert", laGr, uf.latency());
        }
        CHECK (tdOk && sc.emulated && sc.kit.kind == fxkit::dyn::kWave && first > later * 3.0,
               "al canal: SPLTD-C amb les claus del WAVE; el WAVE sona al lloc COMP (el primer bloc, x%.1f del d'estable)", first / std::max (later, 1e-9));
    }

    std::printf ("--- Efectes nostres als inserts ---\n");
    {
        Model m; m.newScene (1);
        const int ch = mainFirst (m)[1];
        CHECK (m.addFxInsert (ch, "fx-1", "ST-DL") == 0 && m.getText (ch, "ins/0/type") == "fx" && m.getText (ch, "ins/0/mdl") == "ST-DL"
               && m.getNum (ch, "ins/0/time", 0) == 333 && m.getNum (ch, "ins/0/fxmix", 0) == 100 && m.addFxInsert (ch, "x", "NO-HI-ES") < 0,
               "un ST-DL a l'insert del canal, amb els valors per defecte (TIME 333 ms)");
        FxRack fr; fr.setRate (48000);
        InsertResolver res = [&] (int, int, const wing::JValue& v) -> std::shared_ptr<InsertProcessor> { return Model::text (&v, "type") == "fx" ? fr.resolve (v) : nullptr; };
        Engine e; e.prepare (48000);
        auto pub = [&] { fr.beginResolve(); e.publish (m.state (res)); fr.endResolve(); };
        Card c (480, 2, 2);
        // un impuls: amb TIME 100 ms surt 4800 mostres més tard
        m.setNum (ch, "ins/0/time", 100); m.setNum (ch, "ins/0/feed", 0);
        pub();
        c.run (e, 2);
        std::vector<float> L;
        for (int b = 0; b < 15; ++b) { std::fill (c.in[0].begin(), c.in[0].end(), 0.0f); if (b == 0) c.in[0][10] = 1.0f; c.run (e); L.insert (L.end(), c.out[0].begin(), c.out[0].end()); }
        int first = -1; for (int i = 0; i < (int) L.size(); ++i) if (std::abs (L[(size_t) i]) > 0.02f) { first = i; break; }
        CHECK (first >= 4790 && first <= 4830, "ST-DL a 100 ms: l'impuls surt a la mostra %d (10 + 4800)", first);
        // fxmix 0: el so passa sec, exacte
        const auto sigBefore = m.state().strips[0].sig;
        m.setNum (ch, "ins/0/fxmix", 0);
        CHECK (m.state().strips[0].sig == sigBefore, "moure un paràmetre de l'efecte no reconfigura la tira (sig igual)");
        pub(); c.run (e, 2);
        for (int i = 0; i < c.N; ++i) c.in[0][(size_t) i] = 0.25f * (float) std::sin (0.05 * i);
        c.run (e);
        CHECK (std::abs (c.out[0][100] - 0.25f * (float) std::sin (0.05 * 100) * 0.70710678f) < 1e-5f, "FX MIX a 0: el so passa sec (%.5f)", c.out[0][100]);
        // tots els models: sense petar i sense NaN, en una tira mono i en una d'estèreo
        Model a; a.newScene (0);
        const int mono = a.addStrip (Kind::Channel, false), st = a.addStrip (Kind::Channel, true);
        int n = 0, bad = 0;
        std::string badNames, silent;
        for (const auto& fm : fxkit::catalog())
        {
            const std::string u = "u" + std::to_string (n++);
            a.addFxInsert (mono, u + "m", fm.code); a.addFxInsert (st, u + "s", fm.code);
        }
        FxRack fa; fa.setRate (48000);
        InsertResolver ra = [&] (int, int, const wing::JValue& v) -> std::shared_ptr<InsertProcessor> { return fa.resolve (v); };
        Engine ea; ea.prepare (48000); fa.beginResolve(); ea.publish (a.state (ra)); fa.endResolve();
        Card ca (256, 4, 2);
        double peak = 0;
        for (int b = 0; b < 40; ++b)
        {
            for (int k = 0; k < 4; ++k) for (int i = 0; i < ca.N; ++i) ca.in[(size_t) k][(size_t) i] = 0.05f * (float) std::sin (0.01 * (k + 1) * (b * ca.N + i));
            ca.run (ea);
            for (auto& o : ca.out) for (float v : o) { if (! std::isfinite (v)) ++bad; else peak = std::max (peak, (double) std::abs (v)); }
        }
        // i un per un (que cap no doni NaN per culpa d'un altre)
        for (const auto& fm : fxkit::catalog())
        {
            Model one; one.newScene (1);
            one.addFxInsert (mainFirst (one)[1], "one", fm.code);
            FxRack fo; fo.setRate (48000);
            InsertResolver ro = [&] (int, int, const wing::JValue& v) -> std::shared_ptr<InsertProcessor> { return fo.resolve (v); };
            Engine eo; eo.prepare (48000); fo.beginResolve(); eo.publish (one.state (ro)); fo.endResolve();
            Card co (256, 1, 2);
            bool ok = true;
            double pk = 0;
            for (int b = 0; b < 120 && ok; ++b)
            {
                for (int i = 0; i < co.N; ++i) co.in[0][(size_t) i] = 0.3f * (float) std::sin (0.03 * (b * co.N + i));
                co.run (eo);
                for (float v : co.out[0]) { ok = ok && std::isfinite (v) && std::abs (v) < 100.0f; pk = std::max (pk, (double) std::abs (v)); }
            }
            if (! ok) { ++bad; badNames += std::string (" ") + fm.code; }
            if (pk < 1e-4) silent += std::string (" ") + fm.code;
        }
        std::printf ("       (en sortir muts amb un sinus a -10 dBFS:%s)\n", silent.empty() ? " cap" : silent.c_str());
        // canvis mentre sona: paràmetres, treure i posar efectes (amb fils; per a -fsanitize=thread)
        {
            Model w; w.newScene (4);
            const auto wi = mainFirst (w);
            FxRack fw; fw.setRate (48000);
            InsertResolver rw = [&] (int, int, const wing::JValue& v) -> std::shared_ptr<InsertProcessor> { return fw.resolve (v); };
            Engine ew; ew.prepare (48000);
            TaskPool pw (2);
            ew.setRunner (&pw);
            auto pubw = [&] { fw.beginResolve(); ew.publish (w.state (rw)); fw.endResolve(); };
            for (int k = 1; k <= 4; ++k) w.addFxInsert (wi[(size_t) k], "w" + std::to_string (k), k % 2 ? "HALL" : "ST-DL");
            pubw();
            std::atomic<bool> stop { false };
            std::atomic<int> blocks { 0 };
            std::thread audio ([&] { Card cw (128, 4, 2); for (auto& v : cw.in) for (auto& x : v) x = 0.1f; while (! stop.load()) { cw.run (ew); ++blocks; } });
            const char* models[] = { "HALL", "ST-DL", "CHORUS", "*EVEN*", "C5-CMB", "LIMITER" };
            for (int k = 0; k < 300; ++k)
            {
                const int s = wi[(size_t) (1 + k % 4)];
                if (k % 7 == 0) { w.removeInsert (s, 0); w.addFxInsert (s, "n" + std::to_string (k), models[k % 6]); }
                else w.setNum (s, "ins/0/fxmix", k % 100);
                pubw(); ew.collect();
                if (k % 20 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (1));
            }
            std::this_thread::sleep_for (std::chrono::milliseconds (20));
            stop = true; audio.join(); ew.collect();
            CHECK (blocks.load() > 10 && fw.size() == 4, "300 canvis d'efectes (paràmetres, treure i posar) mentre sona amb fils: sense errors (%d blocs)", blocks.load());
        }
        CHECK (bad == 0, "tots els %d efectes (els de la WING i els circuits) com a inserts (mono i estèreo, i un per un): sense NaN ni salts%s", n, badNames.c_str());
        (void) peak;
    }

    std::printf ("--- En paral·lel: el mateix que en sèrie ---\n");
    {
        Model m; m.newScene (48);
        std::vector<int> buses;
        for (int k = 0; k < 8; ++k) buses.push_back (m.addStrip (Kind::Bus, true));
        const auto ids = mainFirst (m);
        for (int id : ids)
            if (m.kind (id) == Kind::Channel)
            {
                m.addSend (id, buses[(size_t) (id % 8)], -6.0f, TapPost);
                m.setFlag (id, "dyn/on", true); m.setNum (id, "dyn/thr", -20);
                m.addEqBand (id, mixer::pq::Bell, 400, 4, 1.4);
                m.setNum (id, "pan", (id * 37) % 200 - 100);
            }
        const int mtx = m.addStrip (Kind::Matrix, true);
        m.addSend (ids[0], mtx);
        m.setOut (4, mtx, TapPost, 1);
        Card c (512, 48, 8);
        auto fill = [&] (int b) { for (int k = 0; k < 48; ++k) for (int i = 0; i < c.N; ++i) c.in[(size_t) k][(size_t) i] = 0.3f * (float) std::sin (0.001 * (k + 1) * (b * c.N + i) + k); };
        auto render = [&] (Engine& e, int blocks)
        {
            std::vector<float> o;
            for (int b = 0; b < blocks; ++b) { fill (b); c.run (e); for (int k : { 0, 1, 4 }) o.insert (o.end(), c.out[(size_t) k].begin(), c.out[(size_t) k].end()); }
            return o;
        };
        Engine s; s.prepare (48000); s.publish (m.state());
        const auto a = render (s, 20);
        TaskPool pool (3);
        Engine p; p.prepare (48000); p.setRunner (&pool); p.publish (m.state());
        const auto b = render (p, 20);
        double diff = 0; for (size_t i = 0; i < a.size(); ++i) diff = std::max (diff, (double) std::abs (a[i] - b[i]));
        double peak = 0; for (float v : a) peak = std::max (peak, (double) std::abs (v));
        CHECK (diff == 0.0 && peak > 0.01, "48 canals, 8 busos, una matriu: amb 3 fils més surt igual bit a bit (pic %.2f)", peak);
        // fils actius que canvien mentre sona, i els fils que es tornen a preparar (workgroup): el mateix so
        std::atomic<int> setups { 0 };
        TaskPool pool2 (4, [&] (int) { ++setups; }, 50);
        Engine q; q.prepare (48000); q.setRunner (&pool2); q.publish (m.state());
        std::vector<float> o2;
        for (int b = 0; b < 20; ++b)
        {
            pool2.setActive (b % 5);                                   // 0 (tot al que crida), 1, 2, 3, 4
            if (b % 4 == 0) pool2.refreshThreads();
            fill (b); c.run (q);
            for (int k : { 0, 1, 4 }) o2.insert (o2.end(), c.out[(size_t) k].begin(), c.out[(size_t) k].end());
        }
        std::this_thread::sleep_for (std::chrono::milliseconds (150));
        double diff2 = 0; for (size_t i = 0; i < a.size(); ++i) diff2 = std::max (diff2, (double) std::abs (a[i] - o2[i]));
        CHECK (diff2 == 0.0 && setups.load() > 4 && pool2.active() == 4 && m.state().strips.size() > 0 && q.parallelWork() == 48,
               "canviar quants fils hi treballen (0-4) mentre sona: igual bit a bit; refreshThreads torna a preparar els fils (%d vegades); feina del nivell més ample = %d",
               setups.load(), q.parallelWork());
        // el que costa cada tira, mesurat mentre sona, i els fils que en surten (automàtic)
        const auto costs = q.levelCosts();
        size_t nc = 0; bool measured = true;
        for (const auto& lv : costs) for (float v : lv) { ++nc; measured = measured && v > 0; }
        CHECK (nc == m.state().strips.size() && measured,
               "el cost de cada tira es mesura mentre sona (%d tires en %d nivells)", (int) nc, (int) costs.size());
        const std::vector<std::vector<float>> cheap (1, std::vector<float> (48, 100.0f));
        std::vector<std::vector<float>> heavy (1, std::vector<float> (48, 100.0f));
        heavy[0][0] = 10000.0f;                                        // (un plugin que costa com 100 canals)
        const std::vector<std::vector<float>> few (1, std::vector<float> (8, 10.0f));
        const int kc = Engine::bestThreads (cheap, 512, 7), kh = Engine::bestThreads (heavy, 512, 7), kf = Engine::bestThreads (few, 64, 7);
        CHECK (kc == 7 && kh == 1 && kf == 0 && Engine::bestThreads ({}, 512, 7) == 0,
               "fils automàtics: 48 tires iguals, %d de més; una tira molt cara i 47 de barates, %d (la cara va sola, la resta en un altre); 8 tires lleugeres, %d",
               kc, kh, kf);
    }

    std::printf ("--- Els fils, entre bloc i bloc (TaskPool::rest) ---\n");
    {
        // Blocs cada 2 ms i fils que giren fins a 3 ms: sense rest giren tota l'estona entre blocs; amb rest, dormen (i
        // la feina es fa igual: la parallelFor següent els desperta)
        TaskPool pool (3, {}, 3000);
        std::atomic<long> sum { 0 };
        auto run = [&] (bool rest)
        {
            const double c0 = cpuMs();
            for (int b = 0; b < 150; ++b)
            {
                pool.parallelFor (12, [] (void* c, int i) { static_cast<std::atomic<long>*> (c)->fetch_add (i + 1); }, &sum);
                if (rest) pool.rest();
                std::this_thread::sleep_for (std::chrono::milliseconds (2));
            }
            return cpuMs() - c0;
        };
        const double spinning = run (false), resting = run (true);
        CHECK (sum.load() == 2L * 150 * 78 && resting < spinning / 4,
               "3 fils, blocs cada 2 ms: CPU %.0f ms girant entre blocs, %.0f ms amb rest (la feina, tota feta)", spinning, resting);
    }

    std::printf ("--- Canvis mentre sona (fils) ---\n");
    {
        Model m; m.newScene (16);
        Engine e; e.prepare (48000); e.publish (m.state());
        TaskPool pool (2);
        e.setRunner (&pool);
        std::atomic<bool> stop { false };
        std::atomic<int> blocks { 0 };
        std::thread audio ([&]
        {
            Card c (256, 16, 2);
            for (auto& v : c.in) for (auto& x : v) x = 0.1f;
            while (! stop.load()) { c.run (e); ++blocks; }
        });
        int changes = 0;
        for (int k = 0; k < 300; ++k)
        {
            const auto ids = mainFirst (m);
            if (k % 3 == 0) m.addStrip (k % 2 ? Kind::Bus : Kind::Channel, k % 4 == 0);
            else if (k % 3 == 1 && ids.size() > 4) m.removeStrip (ids.back());
            else m.setNum (ids[1], "fdr", -(k % 30));
            e.publish (m.state());
            ++changes;
            if (k % 10 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        std::this_thread::sleep_for (std::chrono::milliseconds (20));
        stop = true; audio.join();
        e.collect();
        CHECK (blocks.load() > 10, "300 canvis (crear i esborrar tires) mentre sona amb 2 fils: sense errors (%d blocs)", blocks.load());
    }
    {
        // Retards de compensació mentre sona: la latència d'un insert creix (el retard es torna a fer més gran) i un
        // envio retardat s'esborra i es torna a crear. El pla vell ha de seguir tenint els seus retards fins que es
        // retira (amb -fsanitize=address, abans sortia "heap-use-after-free")
        struct VarInsert : InsertProcessor { std::atomic<int> l { 100 }; void process (float*, float*, int) override {} int latency() const override { return l.load(); } };
        Model m; m.newScene (2);
        const auto ids = mainFirst (m);
        const int main = ids[0], ch1 = ids[1], ch2 = ids[2];
        auto& ins = *Model::node (m.strip (ch1), "ins");
        wing::JValue slot; slot.type = wing::JValue::Object; slot.make ("type")->setString ("test");
        ins.items.push_back (slot);
        auto var = std::make_shared<VarInsert>();
        InsertResolver res = [&] (int id, int k, const wing::JValue&) -> std::shared_ptr<InsertProcessor> { return id == ch1 && k == 0 ? var : nullptr; };
        Engine e; e.prepare (48000); e.publish (m.state (res));
        std::atomic<bool> stop { false };
        std::atomic<int> blocks { 0 };
        std::thread audio ([&]
        {
            Card c (256, 2, 2);
            for (auto& v : c.in) for (auto& x : v) x = 0.1f;
            while (! stop.load()) { c.run (e); ++blocks; }
        });
        for (int k = 0; k < 2000; ++k)
        {
            var->l = (k % 2) ? 100 + 7 * k : 100;
            if (k % 3 == 0) m.removeSend (ch2, main); else if (m.sendIndex (ch2, main) < 0) m.addSend (ch2, main);
            e.publish (m.state (res));
            if (k % 50 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        stop = true; audio.join();
        e.collect();
        CHECK (blocks.load() > 10, "2000 canvis de latència i d'envios retardats mentre sona: sense errors (%d blocs)", blocks.load());
    }


    std::printf ("--- Timecode (LTC, MTC, MSC) ---\n");
    {
        tc::Time t;
        CHECK (tc::parse ("01:02:03:04", t) && t.h == 1 && t.m == 2 && t.s == 3 && t.f == 4 && tc::text (t) == "01:02:03:04", "llegeix i escriu una hora (01:02:03:04)");
        CHECK (tc::parse ("1:2:3", t) && t.f == 0 && ! tc::parse ("25:00:00:00", t) && ! tc::parse ("hola", t) && ! tc::parse ("1:2", t), "hores curtes i hores dolentes");
        // 29,97 DF: cada minut se salten el 0 i l'1, menys cada 10 minuts
        tc::Time d { 0, 0, 59, 29, tc::R2997DF };
        const tc::Time d1 = tc::add (d, 1);
        tc::Time e { 0, 9, 59, 29, tc::R2997DF };
        const tc::Time e1 = tc::add (e, 1);
        CHECK (d1.m == 1 && d1.s == 0 && d1.f == 2 && e1.m == 10 && e1.s == 0 && e1.f == 0, "29,97 DF: 00:00:59;29 + 1 = 00:01:00;02 i 00:09:59;29 + 1 = 00:10:00;00");
        bool round = true;
        for (int r : { tc::R24, tc::R25, tc::R2997DF, tc::R30 })
            for (int64_t n = 0; n < tc::framesPerDay (r); n += 997) if (tc::toFrames (tc::fromFrames (n, r)) != n) round = false;
        CHECK (round, "fotogrames -> hora -> fotogrames, a totes les freqüències (tot el dia)");

        // LTC: el generador de dalt, pel lector en blocs de 64, a diverses freqüències
        for (const auto& [rate, sr] : std::initializer_list<std::pair<int, double>> { { tc::R25, 48000.0 }, { tc::R24, 48000.0 }, { tc::R30, 96000.0 }, { tc::R2997DF, 44100.0 } })
        {
            const tc::Time start { 1, 0, 59, 0, rate };
            auto sig = tc::ltcSignal (start, 60, sr, 0.25f);
            for (size_t i = 0; i < sig.size(); ++i) sig[i] += 0.01f * (float) std::sin (0.37 * (double) i);   // (una mica de brossa)
            tc::LtcReader rd;
            rd.prepare (sr);
            std::vector<float> silence (2000, 0.0f);
            rd.process (silence.data(), (int) silence.size());
            for (size_t i = 0; i < sig.size(); i += 64) rd.process (sig.data() + i, (int) std::min<size_t> (64, sig.size() - i));
            tc::Time got; uint32_t seq = 0;
            const bool ok = tc::unpack (rd.out.load(), got, seq);
            // l'últim fotograma (el 59) es llegeix en acabar: el lector diu el següent
            const tc::Time want = tc::add (start, 60);
            CHECK (ok && got == want && seq >= 58, "LTC a %s fps (%.1f kHz): %s (ha d'anar a %s), %u fotogrames llegits", tc::rateName (rate), sr / 1000.0,
                   tc::text (got).c_str(), tc::text (want).c_str(), seq);
        }
        {
            // LTC amb el senyal girat (fase invertida) i molt baix (-40 dBFS)
            const tc::Time start { 10, 20, 30, 0, tc::R25 };
            auto sig = tc::ltcSignal (start, 30, 48000.0, -0.01f);
            tc::LtcReader rd; rd.prepare (48000.0);
            rd.process (sig.data(), (int) sig.size());
            tc::Time got; uint32_t seq = 0;
            CHECK (tc::unpack (rd.out.load(), got, seq) && got == tc::add (start, 30), "LTC invertit i a -40 dBFS: %s", tc::text (got).c_str());
        }
        {
            // El bit de correcció de polaritat: un nombre parell d'uns a tots els fotogrames (de tot el dia, saltant)
            bool even = true;
            for (int r : { tc::R24, tc::R25, tc::R2997DF, tc::R30 })
                for (int64_t n = 0; n < tc::framesPerDay (r); n += 131)
                {
                    uint8_t b[80]; tc::ltcBits (tc::fromFrames (n, r), b, 0x12345678u);
                    int ones = 0; for (int i = 0; i < 80; ++i) ones += b[i];
                    if (ones & 1) even = false;
                }
            CHECK (even, "LTC: el bit de polaritat fa parells els uns de cada fotograma (les quatre freqüències)");
        }
        {
            // El generador del plugin (LtcWriter), pel lector: les sis velocitats, a 44,1, 48 i 96 kHz, en blocs de 37
            struct Cfg { int rate; bool pull; const char* name; int reads; };
            const Cfg cfgs[] = { { tc::R24, true, "23,976", tc::R24 }, { tc::R24, false, "24", tc::R24 }, { tc::R25, false, "25", tc::R25 },
                                 { tc::R2997DF, false, "29,97 DF", tc::R2997DF }, { tc::R30, true, "29,97 ND", tc::R30 }, { tc::R30, false, "30", tc::R30 } };
            for (const auto& c : cfgs)
            {
                bool allOk = true;
                std::string detail;
                for (double sr : { 44100.0, 48000.0, 96000.0 })
                {
                    tc::LtcWriter wr; wr.prepare (sr); wr.setRate (c.rate, c.pull);
                    tc::LtcReader rd; rd.prepare (sr);
                    const tc::Time start { 9, 59, 58, 3, c.rate };
                    double pos = (double) tc::toFrames (start);
                    const int total = (int) (sr * 3.013);             // (no just al final d'un fotograma)
                    std::vector<float> buf (37);
                    float peak = 0.0f;
                    for (int done = 0; done < total; done += 37)
                    {
                        const int n = std::min (37, total - done);
                        pos = wr.render (buf.data(), n, pos, 0.25f);
                        for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (buf[(size_t) i]));
                        rd.process (buf.data(), n);
                    }
                    // l'últim fotograma acabat: el lector diu el que va després, que és el que sona ara
                    tc::Time got; uint32_t seq = 0;
                    const tc::Time want = tc::fromFrames ((int64_t) std::floor (pos), c.rate);
                    const bool ok = tc::unpack (rd.out.load(), got, seq) && got.h == want.h && got.m == want.m && got.s == want.s
                                    && got.f == want.f && got.rate == c.reads && seq >= 70 && peak <= 0.25f;
                    if (! ok) { allOk = false; detail += " " + tc::text (got) + " (" + tc::text (want) + ")"; }
                }
                CHECK (allOk, "generador d'LTC a %s fps (44,1 / 48 / 96 kHz), passant de les 10:00:00:00, llegit%s", c.name, detail.c_str());
            }
            // Salts (el DAW localitza): de 01:00:00:00 a 10:20:30:00 i enrere a 00:00:05:00, sense trencar la bifase
            tc::LtcWriter wr; wr.prepare (48000.0); wr.setRate (tc::R25);
            tc::LtcReader rd; rd.prepare (48000.0);
            std::vector<float> buf (512);
            bool jumps = true;
            for (const char* at : { "01:00:00:00", "10:20:30:00", "00:00:05:00" })
            {
                tc::Time t; tc::parse (at, t); t.rate = tc::R25;
                double pos = (double) tc::toFrames (t);
                for (int k = 0; k < 94; ++k) { pos = wr.render (buf.data(), 512, pos, 0.5f); rd.process (buf.data(), 512); }   // (1 s)
                tc::Time got; uint32_t seq = 0;
                if (! tc::unpack (rd.out.load(), got, seq) || tc::toFrames (got) != (int64_t) std::floor (pos)) jumps = false;
            }
            CHECK (jumps, "generador d'LTC: salta endavant i enrere i el lector el segueix");
            // Tots els fotogrames comencen amb el mateix signe (es pot saltar a qualsevol lloc) i els flancs tenen pujada
            tc::LtcWriter w2; w2.prepare (48000.0); w2.setRate (tc::R30);
            bool same = true;
            for (int64_t n = 1000; n < 1600; ++n) if (w2.valueAt ((double) n - 1e-4) <= 0.5f || w2.valueAt ((double) n + 0.3 / 80.0) >= -0.5f) same = false;
            const double edge = 1000.0, w = 31.25e-6 * 30.0;
            const float mid = w2.valueAt (edge + w * 0.5), early = w2.valueAt (edge + w * 0.1), late = w2.valueAt (edge + w * 1.01);
            CHECK (same && std::abs (mid) < 0.01f && early > 0.7f && late < -0.99f, "generador d'LTC: tots els fotogrames comencen igual; el flanc dura 31 us (%.2f, %.2f, %.2f)",
                   early, mid, late);
        }
        {
            // MTC: 8 quarts de fotograma de 01:02:03:04 a 25 fps -> 01:02:03:06 (+2); un fotograma sencer, tal qual
            tc::MtcReader mt;
            const int f = 4, sec = 3, mn = 2, hr = 1, rr = tc::R25;
            const int nib[8] = { f & 15, f >> 4, sec & 15, sec >> 4, mn & 15, mn >> 4, hr & 15, (hr >> 4) | (rr << 1) };
            for (int p = 0; p < 8; ++p) mt.quarter ((uint8_t) (p << 4 | nib[p]));
            tc::Time got; uint32_t seq = 0;
            CHECK (tc::unpack (mt.out.load(), got, seq) && tc::text (got) == "01:02:03:06" && got.rate == tc::R25, "MTC (quarts de fotograma): %s", tc::text (got).c_str());
            const uint8_t full[] = { 0xF0, 0x7F, 0x7F, 0x01, 0x01, (uint8_t) (3 << 5 | 2), 30, 0, 12, 0xF7 };
            CHECK (mt.sysex (full, (int) sizeof full) && tc::unpack (mt.out.load(), got, seq) && tc::text (got) == "02:30:00:12" && got.rate == tc::R30,
                   "MTC (fotograma sencer): %s", tc::text (got).c_str());
            const uint8_t go[] = { 0xF0, 0x7F, 0x01, 0x02, 0x01, 0x01, '3', '.', '2', 0x00, '1', 0xF7 };
            const uint8_t go0[] = { 0xF0, 0x7F, 0x7F, 0x02, 0x01, 0x01, 0xF7 };
            std::string cue, cue0 = "x";
            CHECK (tc::mscGo (go, (int) sizeof go, cue) && cue == "3.2" && tc::mscGo (go0, (int) sizeof go0, cue0) && cue0.empty(), "MSC GO: el cue \"3.2\" i GO sense número");
        }
    }

    std::printf ("--- Escenes del xou (Scenes.h) ---\n");
    {
        Model m; m.newScene (4);
        const auto ids = mainFirst (m);                       // main, CH 1..4
        const int bus = m.addStrip (Kind::Bus, true);
        const int a = ids[1], b = ids[2], c = ids[3];
        m.setNum (a, "fdr", -5); m.setNum (b, "fdr", -10); m.setText (a, "name", "Veu");
        m.addSend (a, bus, -3.0f);
        m.addEqBand (a, pq::Bell, 1000, 3, 1, 12);
        const int s0 = scenes::addSong (m, "Cançó 1", "Inici");
        CHECK (s0 == 0 && scenes::count (m) == 1 && scenes::subCount (m, 0) == 1 && scenes::songName (m, 0) == "Cançó 1", "una escena nova, amb la sub-escena Inici");
        // la segona part: tot diferent
        m.setNum (a, "fdr", -20); m.setNum (b, "fdr", 0); m.setText (a, "name", "Cor"); m.setNum (a, "eq/bands/0/g", -6);
        m.removeSend (a, bus); m.addSend (b, bus, -1.0f);
        m.setFlag (c, "mute", true);
        scenes::addSub (m, 0, "Tornada");
        CHECK (scenes::subCount (m, 0) == 2, "una sub-escena nova");
        // una part nova no té res a l'abast: cridar-la no canvia res
        {
            const auto e = scenes::scope (m, 0, 1);
            CHECK (e.mods == 0 && e.strips.empty() && ! e.outs && ! e.rec && scenes::scope (m, 0, 0).mods == 0,
                   "una part nova (i la primera d'una escena nova), sense res a l'abast");
            m.setNum (a, "fdr", -40);
            scenes::recall (m, 0, 0);
            CHECK (near (m.getNum (a, "fdr"), -40, 1e-9) && m.name (a) == "Cor" && m.getFlag (c, "mute"), "cridar-la amb l'abast buit no canvia res");
            m.setNum (a, "fdr", -20);
        }
        scenes::setScope (m, 0, 0, {}); scenes::setScope (m, 0, 1, {});    // (a partir d'aquí: tot)
        // es crida la primera: tot torna
        const auto before = m.version();
        scenes::recall (m, 0, 0);
        CHECK (m.version() != before && near (m.getNum (a, "fdr"), -5, 1e-9) && near (m.getNum (b, "fdr"), -10, 1e-9) && m.name (a) == "Veu"
               && near (m.getNum (a, "eq/bands/0/g"), 3, 1e-9) && m.sendIndex (a, bus) >= 0 && m.sendIndex (b, bus) < 0 && ! m.getFlag (c, "mute"),
               "cridar Inici: faders, nom, EQ, envios i mute tornen");
        scenes::recall (m, 0, 1);
        CHECK (near (m.getNum (a, "fdr"), -20, 1e-9) && m.sendIndex (b, bus) >= 0 && m.sendIndex (a, bus) < 0 && m.getFlag (c, "mute"), "cridar Tornada");

        // l'abast: només el FADER de la tira a
        Model::Scope sc; sc.mods = 0; sc.strips[a] = Model::ModFader;
        scenes::setScope (m, 0, 0, sc);
        scenes::recall (m, 0, 0);
        CHECK (near (m.getNum (a, "fdr"), -5, 1e-9) && m.name (a) == "Cor" && near (m.getNum (b, "fdr"), 0, 1e-9) && m.getFlag (c, "mute"),
               "abast (la tira a, només FADER): el fader de a torna; el nom, la tira b i el mute de c, no");
        const auto sc2 = scenes::scope (m, 0, 0);
        CHECK (sc2.mods == 0 && sc2.strips.size() == 1 && sc2.of (a) == Model::ModFader && sc2.of (b) == 0 && sc2.outs && ! sc2.rec, "l'abast es desa i es llegeix");
        // només els MUTE (de totes les tires): el fader i el pan no
        scenes::recall (m, 0, 1);
        m.setNum (a, "pan", 40);
        Model::Scope mutes; mutes.mods = Model::ModMute; mutes.outs = false;
        scenes::setScope (m, 0, 0, mutes);
        scenes::recall (m, 0, 0);
        CHECK (! m.getFlag (c, "mute") && near (m.getNum (a, "fdr"), -20, 1e-9) && near (m.getNum (a, "pan"), 40, 1e-9) && m.name (a) == "Cor",
               "abast MUTE: els mutes tornen; el fader, el pan i el nom, no");
        // els MUTE de totes i, a més, el FADER de b
        m.setFlag (c, "mute", true);
        mutes.strips[b] = Model::ModMute | Model::ModFader;
        scenes::setScope (m, 0, 0, mutes);
        const auto sc3 = scenes::scope (m, 0, 0);
        scenes::recall (m, 0, 0);
        CHECK (sc3.of (b) == (Model::ModMute | Model::ModFader) && sc3.of (a) == Model::ModMute && ! m.getFlag (c, "mute") && near (m.getNum (b, "fdr"), -10, 1e-9)
               && near (m.getNum (a, "fdr"), -20, 1e-9), "abast: MUTE a totes i FADER a b");
        m.setNum (a, "pan", 0);
        // una tira amb uns altres mòduls que els de totes: cap (fora de l'abast)
        mutes.strips[a] = 0;
        scenes::setScope (m, 0, 0, mutes);
        m.setFlag (a, "mute", true);
        scenes::recall (m, 0, 0);
        CHECK (scenes::scope (m, 0, 0).of (a) == 0 && m.getFlag (a, "mute"), "abast: MUTE a totes menys a la tira a");
        m.setFlag (a, "mute", false);
        scenes::setScope (m, 0, 0, {});
        scenes::recall (m, 0, 1);
        // l'abast d'abans (un número i les tires): el FADER d'abans era fader, pan i mute
        {
            wing::JValue* o = scenes::sub (m, 0, 0)->make ("scope");
            const std::string t1 = R"({ "all": false, "strips": [ 3, 5 ], "mods": 64, "outs": false })", t2 = R"({ "all": true, "mods": 255 })";
            wing::Parser p (t1); wing::JValue old; p.parse (old);
            *o = old;
            const auto so = scenes::scope (m, 0, 0);
            CHECK (so.mods == 0 && so.of (3) == (Model::ModFader | Model::ModPan | Model::ModMute) && so.of (5) == so.of (3) && so.of (4) == 0 && ! so.outs,
                   "l'abast d'abans es llegeix (FADER: fader, pan i mute): %u %u %u %d", so.mods, so.of (3), so.of (5), (int) so.outs);
            *o = wing::JValue(); wing::Parser p2 (t2); p2.parse (*o);
            CHECK (scenes::scope (m, 0, 0).mods == Model::ModAll, "l'abast d'abans 255: tot");
            scenes::setScope (m, 0, 0, {});
        }

        // RECALL SAFE: la tira b no es toca
        m.setSafe (b, true);
        const auto sigOf = [&] (int id) { for (const auto& x : m.state().strips) if (x.id == id) return x.sig; return std::string(); };
        const std::string sigSafe = sigOf (b);
        m.setSafe (b, false);
        CHECK (sigSafe == sigOf (b), "el SAFE no reconfigura la tira (no és a la signatura)");
        m.setSafe (b, true);
        scenes::recall (m, 0, 0);
        CHECK (near (m.getNum (a, "fdr"), -5, 1e-9) && near (m.getNum (b, "fdr"), 0, 1e-9) && m.safe (b), "SAFE: la tira b no canvia i continua SAFE");
        m.setSafe (b, false);
        // SAFE per mòduls: a la tira a, el MUTE; a totes, el NOM
        scenes::recall (m, 0, 1);
        m.setSafeMods (a, Model::ModMute);
        m.setGlobalSafeMods (Model::ModName);
        m.setFlag (a, "mute", true); m.setText (b, "name", "Baix");
        CHECK (! m.safe (a) && m.safeMods (a) == Model::ModMute && m.safeOf (b) == Model::ModName && sigSafe == sigOf (b), "SAFE per mòduls (no reconfigura)");
        scenes::recall (m, 0, 0);
        CHECK (m.getFlag (a, "mute") && near (m.getNum (a, "fdr"), -5, 1e-9) && m.name (a) == "Cor" && m.name (b) == "Baix" && near (m.getNum (b, "fdr"), -10, 1e-9),
               "SAFE MUTE a la tira a i NOM a totes: el mute de a i els noms es queden; els faders tornen");
        {
            Model l2; l2.load (m.save());
            CHECK (l2.safeMods (a) == Model::ModMute && l2.globalSafeMods() == Model::ModName, "el SAFE per mòduls es desa");
        }
        m.setSafeMods (a, 0); m.setGlobalSafeMods (0);
        m.setFlag (a, "mute", false); m.setText (a, "name", "Veu"); m.setText (b, "name", "B");
        CHECK (m.safeOf (a) == 0 && m.strip (a)->child ("safe") == nullptr, "sense SAFE, la clau no hi és");

        // E/S: les sortides; amb el SAFE d'E/S, no
        m.setOut (5, a, TapPre, 0);
        scenes::recall (m, 0, 0);
        CHECK (m.findOut (5) == nullptr, "les sortides (E/S) tornen a les de la foto");
        m.setOut (5, a, TapPre, 0); m.setGlobalSafe ("outs", true);
        scenes::recall (m, 0, 0);
        CHECK (m.findOut (5) != nullptr, "amb E/S SAFE, les sortides no es toquen");
        m.setGlobalSafe ("outs", false);

        // una tira que no hi era a la foto no es toca; una esborrada, tampoc peta
        const int nova = m.addStrip (Kind::Channel, false);
        m.setNum (nova, "fdr", -7);
        m.removeStrip (c);
        scenes::recall (m, 0, 1);
        CHECK (near (m.getNum (nova, "fdr"), -7, 1e-9) && m.strip (c) == nullptr && near (m.getNum (a, "fdr"), -20, 1e-9), "les tires noves no es toquen i les esborrades no tornen");

        // un envio de la foto que ara faria un bucle (amb una tira fora de l'abast) no s'hi posa
        {
            Model n; n.newScene (1);
            const int x = mainFirst (n)[1];
            const int b1 = n.addStrip (Kind::Bus, true), b2 = n.addStrip (Kind::Bus, true);
            n.addSend (b1, b2);
            scenes::addSong (n, "A", "1");
            n.removeSend (b1, b2); n.addSend (b2, b1);
            Model::Scope only; only.mods = 0; only.strips[b1] = Model::ModAll;
            scenes::setScope (n, 0, 0, only);
            scenes::recall (n, 0, 0);
            CHECK (n.sendIndex (b1, b2) < 0 && n.sendIndex (b2, b1) >= 0, "un envio que faria un bucle no s'hi posa");
            (void) x;
        }

        // plugins: la crida diu on són (perquè l'app hi posi l'estat)
        {
            Model n; n.newScene (1);
            const int x = mainFirst (n)[1];
            n.addInsert (x, { { "uid", "u1" }, { "type", "plugin" }, { "name", "P" }, { "state", "AAAA" } });
            n.setDynPlugin (x, "dyn", { { "uid", "u2" }, { "type", "plugin" }, { "name", "Q" }, { "state", "BBBB" } });
            scenes::addSong (n, "A", "1");
            scenes::setScope (n, 0, 0, {});
            n.setQuiet (x, "ins/0/state", "CCCC");
            auto plugs = scenes::recall (n, 0, 0);
            CHECK (plugs.size() == 2 && n.getText (x, "ins/0/state") == "AAAA" && n.getText (x, "ins/0/uid") == "u1" && n.getText (x, "dyn/plugin/uid") == "u2",
                   "plugins: la foto torna amb el mateix uid i l'estat desat (%d camins)", (int) plugs.size());
            Model::Scope f; f.mods = Model::ModFader;
            scenes::setScope (n, 0, 0, f);
            CHECK (scenes::recall (n, 0, 0).empty(), "sense INSERTS ni DINÀMICA a l'abast, cap plugin");
            // només un efecte: els INSERTS d'una tira (el retorn de la reverb); la resta no es toca
            const int fx = n.addStrip (Kind::Bus, true);
            n.addFxInsert (fx, "rv", "HALL");
            n.setNum (fx, "ins/0/fxmix", 100); n.setNum (fx, "fdr", -3);
            scenes::store (n, 0, 0);
            n.setNum (fx, "ins/0/fxmix", 30); n.setNum (fx, "fdr", -9); n.setQuiet (x, "ins/0/state", "DDDD");
            Model::Scope one; one.mods = 0; one.strips[fx] = Model::ModInserts;
            scenes::setScope (n, 0, 0, one);
            plugs = scenes::recall (n, 0, 0);
            CHECK (plugs.empty() && n.getNum (fx, "ins/0/fxmix", 0) == 100 && n.getText (fx, "ins/0/uid") == "rv" && near (n.getNum (fx, "fdr"), -9, 1e-9)
                   && n.getText (x, "ins/0/state") == "DDDD", "només un efecte: torna l'efecte d'aquella tira (el fader i els altres plugins, no)");
        }

        // s'ordenen per timecode: les parts sense hora van darrere de la d'abans; les escenes, només si mira tot el xou
        {
            Model n; n.newScene (1);
            scenes::addSong (n, "A", "x");
            scenes::addSub (n, 0, "c"); scenes::setTc (n, 0, 1, "00:01:00:00");
            scenes::addSub (n, 0, "c2");
            scenes::addSub (n, 0, "b"); scenes::setTc (n, 0, 3, "00:00:30:00");
            auto names = [&] (int k) { std::string s; for (int j = 0; j < scenes::subCount (n, k); ++j) s += scenes::subName (n, k, j) + " "; return s; };
            std::pair<int, int> cur { 0, 2 }, none { -1, -1 };
            CHECK (scenes::sortByTc (n, { &cur, &none }) && names (0) == "x b c c2 " && cur == P (0, 3) && none == P (-1, -1),
                   "les parts per l'hora (la sense hora, amb la d'abans; la triada la segueix): %s", names (0).c_str());
            CHECK (! scenes::sortByTc (n), "ja ordenades: res");
            scenes::addSong (n, "Z", "z"); scenes::setTc (n, 1, 0, "00:00:10:00");
            CHECK (! scenes::sortByTc (n) && scenes::songName (n, 0) == "A", "si el timecode mira l'escena d'ara, les escenes no es mouen");
            scenes::setWholeShow (n, true);
            std::pair<int, int> song { 0, -1 };
            CHECK (scenes::sortByTc (n, { &cur, &song }) && scenes::songName (n, 0) == "Z" && song == P (1, -1) && cur == P (1, 3),
                   "tot el xou: les escenes per la seva primera hora");
        }

        // el fitxer: les escenes es desen i es tornen a obrir; el desfer no les guarda
        scenes::addSong (m, "Cançó 2", "Intro");
        scenes::setTc (m, 1, 0, "02:00:00:00");
        scenes::addSub (m, 1, "Pont");
        scenes::setTc (m, 1, 1, "02:01:30:00");
        scenes::setTc (m, 0, 1, "00:00:40:00");
        scenes::setProgram (m, 1, 20);
        CHECK (! scenes::setTc (m, 1, 1, "hola") && scenes::tcText (m, 1, 1) == "02:01:30:00", "una hora dolenta no canvia res");
        const std::string file = m.save();
        Model l;
        CHECK (l.load (file) && scenes::count (l) == 2 && scenes::subCount (l, 1) == 2 && scenes::subName (l, 1, 1) == "Pont" && scenes::tcText (l, 1, 1) == "02:01:30:00"
               && scenes::program (l, 1) == 20, "el xou desat porta les escenes (i s'obren)");
        CHECK (m.snapshot().find ("\"scenes\"") == std::string::npos, "el desfer (snapshot) no porta les escenes");
        const std::string snap = m.snapshot();
        scenes::addSong (m, "Cançó 3", "1");
        m.restore (snap);
        CHECK (scenes::count (m) == 3, "desfer no treu les escenes");

        // el Program Change: la posició, o el que té posat
        CHECK (scenes::songForProgram (m, 1) == 0 && scenes::songForProgram (m, 20) == 1 && scenes::songForProgram (m, 2) == -1 && scenes::songForProgram (m, 3) == 2,
               "Program Change: 1 -> la primera, 20 -> la que el té, 2 -> cap (la segona en té un altre)");
        CHECK (scenes::cue (m, "2.2") == P (1, 1) && scenes::cue (m, "1") == P (0, 0) && scenes::cue (m, "9.1").first < 0, "MSC: el cue 2.2, l'1 i un que no hi és");
        // GO i l'anterior
        CHECK (scenes::next (m, 0, 1) == P (1, 0) && scenes::prev (m, 1, 0) == P (0, 1) && scenes::next (m, -1, -1) == P (0, 0)
               && scenes::next (m, 2, 0).first < 0, "GO i ANTERIOR passen de cançó");
        // el timecode: dins de la cançó, o a tot el xou
        tc::Time t; tc::parse ("02:01:00:00", t);
        CHECK (scenes::cueAt (m, 1, t, false) == P (1, 0), "timecode 02:01:00:00 a la cançó 2: Intro");
        tc::parse ("02:01:30:00", t);
        CHECK (scenes::cueAt (m, 1, t, false) == P (1, 1), "timecode 02:01:30:00: Pont (a l'hora justa)");
        tc::parse ("01:59:00:00", t);
        CHECK (scenes::cueAt (m, 1, t, false).first < 0, "abans de la primera hora: cap");
        tc::parse ("00:00:50:00", t);
        CHECK (scenes::cueAt (m, 1, t, false).first < 0 && scenes::cueAt (m, 0, t, false) == P (0, 1) && scenes::cueAt (m, 1, t, true) == P (0, 1),
               "00:00:50:00: a la cançó 2 cap; a la 1, Tornada; a tot el xou, Tornada");
        scenes::setWholeShow (m, true);
        CHECK (scenes::wholeShow (m), "el timecode, a tot el xou");
        // moure i esborrar
        CHECK (scenes::moveSong (m, 0, 1) && scenes::songName (m, 1) == "Cançó 1" && scenes::moveSub (m, 0, 0, 1) && scenes::subName (m, 0, 0) == "Pont"
               && scenes::removeSub (m, 0, 0) && scenes::subCount (m, 0) == 1 && scenes::removeSong (m, 2) && scenes::count (m) == 2, "moure i esborrar escenes i sub-escenes");
    }

    std::printf ("--- Els talls que se senten (AudioBlockLoad) ---\n");
    {
        // 48 kHz, blocs de 64: l'hora de cada bloc (ns) avança el que duren les seves mostres
        const double fs = 48000.0;
        auto ns = [&] (double samples) { return (uint64_t) std::llround (1.0e12 + samples * 1.0e9 / fs); };
        AudioBlockLoad b;
        double pos = 0.0;
        auto block = [&] (int n) { const uint64_t t = ns (pos); b.timeline (&t, n, fs); pos += n; };
        for (int k = 0; k < 1000; ++k) block (64);
        CHECK (b.audible == 0 && b.small == 0, "seguit (1000 blocs): cap tall");
        pos += 64; block (64);
        CHECK (b.audible == 1 && b.lastLost == 64 && b.small == 0, "un bloc que no ha sonat: un tall de 64 mostres");
        pos += 1; block (64); pos -= 2; block (64);
        CHECK (b.audible == 1 && b.small == 2, "salts d'una i dues mostres: no compten (small: %d)", b.small.load());
        pos += 3; block (64);
        CHECK (b.audible == 2 && b.lastLost == 3 && b.maxLost == 64, "tres mostres: ja compta");
        // un buffer de la targeta en dos trossos (JUCE només dona l'hora al primer)
        for (int k = 0; k < 10; ++k) { block (32); b.timeline (nullptr, 32, fs); pos += 32; }
        CHECK (b.audible == 2, "en trossos: cap tall");
        // la targeta torna a començar (una altra hora): no es compara
        b.fresh = true; pos += 100000; block (64); block (64);
        CHECK (b.audible == 2, "en tornar a començar no és un tall");
        b.clearTalls();
        CHECK (b.audible == 0 && b.small == 0 && b.maxLost == 0, "clic: a zero");
        // un bloc que ha trigat més del que dura: amb l'hora de la targeta ja ho diu timeline; sense (l'ASIO de JUCE), és un tall
        CHECK (b.timed && b.overrun (true, 64) == 0 && b.audible == 0, "amb l'hora de la targeta, un bloc tard no es compta a part");
        AudioBlockLoad w;                                                 // (Windows: cap bloc no porta l'hora)
        for (int k = 0; k < 100; ++k) { w.timeline (nullptr, 128, fs); w.overrun (false, 128); }
        w.timeline (nullptr, 128, fs);
        CHECK (! w.timed && w.audible == 0 && w.overrun (true, 128) == 128 && w.audible == 1 && w.lastLost == 128,
               "sense l'hora de la targeta: un bloc tard és un tall d'un bloc");
        w.restart();
        CHECK (! w.timed, "en tornar a començar, l'hora es torna a mirar");
        w.driver = true;                                                  // (la xarxa CLM: compta ella els talls)
        CHECK (w.overrun (true, 128) == 0 && w.warned (2) == 2 && w.audible == 3 && w.lastLost == 128,
               "si el controlador compta els talls (la xarxa CLM), un bloc tard no ho és: ho són els seus avisos");
    }

    std::printf ("--- Un motor, diversos controls (Sync.h) ---\n");
    {
        using sync::JValue;
        // Canvis a l'atzar d'un model (els que fa la interfície)
        auto randomEdit = [] (Model& m, std::mt19937& r, bool structure)
        {
            const auto ids = m.stripIds();
            const int id = ids[(size_t) (r() % ids.size())];
            const int what = (int) (r() % (structure ? 16 : 6));
            switch (what)
            {
                case 0: m.setNum (id, "fdr", -60.0 + (double) (r() % 700) / 10.0); break;
                case 1: m.setFlag (id, "mute", r() % 2 == 0); break;
                case 2: m.setNum (id, "pan", (double) (r() % 200) - 100.0); break;
                case 3: m.setText (id, "name", "T" + std::to_string (r() % 1000)); break;
                case 4: if (m.eqBandCount (id) > 0) m.setNum (id, "eq/bands/" + std::to_string (r() % (unsigned) m.eqBandCount (id)) + "/g", (double) (r() % 24) - 12.0); break;
                case 5: m.setSolo (id, r() % 2 == 0); break;
                case 6: m.addStrip (r() % 2 ? Kind::Channel : Kind::Bus, r() % 2 == 0); break;
                case 7: if (ids.size() > 4 && m.kind (id) != Kind::Main) m.removeStrip (id); break;
                case 8: m.moveStrip (id, (int) (r() % ids.size())); break;
                case 9: if (m.eqBandCount (id) < 6) m.addEqBand (id, 0, 100.0 * (1 + r() % 50), 3.0, 1.0); break;
                case 10: if (m.eqBandCount (id) > 0) m.removeEqBand (id, 0); break;
                case 11: { const int to = ids[(size_t) (r() % ids.size())]; if (m.canSend (id, to)) m.addSend (id, to); else m.removeSend (id, to); break; }
                case 12: m.addFxInsert (id, Model::freshUid(), "HALL"); break;
                case 13: if (m.insertCount (id) > 0) m.removeInsert (id, 0); break;
                case 14: m.setDynModel (id, "dyn", r() % 2 ? "COMP" : "LA2A"); break;
                case 15: m.setNum (kMonitorId, "lvl", -(double) (r() % 30)); break;
            }
        };
        auto sameShow = [] (const Model& a, const Model& b) { return sync::same (a.picture(), b.picture()) && sync::same (a.show(), b.show()); };

        // D'un model a un altre amb les ops (i per text, com per la xarxa)
        {
            Model a, b;
            a.newScene (16); b.load (a.save());
            sync::Mirror ma (a);
            std::mt19937 r (7);
            bool ok = true; size_t faderBytes = 0;
            for (int k = 0; k < 400 && ok; ++k)
            {
                randomEdit (a, r, true);
                if (k % 37 == 0) { mixer::scenes::addSong (a, "E" + std::to_string (k), "P1"); }
                const JValue ops = ma.take();
                JValue back;
                ok = sync::read (sync::write (ops), back);
                sync::Mirror mb (b);
                for (const auto& o : back.items) ok = ok && mb.applyOp (o);
                mb.settle();
                ok = ok && sameShow (a, b);
            }
            CHECK (ok && sync::digest (a) == sync::digest (b) && ! b.anySolo() && b.getNum (kMonitorId, "lvl", 0) == 0,
                   "400 canvis a l'atzar (tires noves, esborrades i mogudes, EQ, envios, inserts, escenes; i solos i monitor, que no hi passen): l'altre model queda igual");
            const int ch = a.stripIds().back();
            a.setNum (ch, "fdr", -3.5);
            faderBytes = sync::write (ma.take()).size();
            CHECK (faderBytes < 80, "moure un fader: %d bytes", (int) faderBytes);
            Model c; c.newScene (4);
            sync::Mirror mc (c);
            mc.setFull (sync::Mirror (a).full());
            CHECK (sameShow (a, c) && sync::digest (a) == sync::digest (c), "el xou sencer (un control que arriba)");
        }

        // Un motor i dos controls: cada un canvia coses (a vegades el mateix fader) mentre els missatges van i vénen
        {
            Model srv; srv.newScene (12);
            Model cm[2];
            sync::Hub hub (srv);
            std::vector<std::unique_ptr<sync::Control>> ctl;
            for (auto& m : cm) { m.newScene (2); ctl.push_back (std::make_unique<sync::Control> (m)); }
            std::deque<std::string> up[2], down[2];                         // control -> motor, motor -> control
            auto msg = [] (const char* t, JValue v) { JValue o = sync::object(); o.members.emplace_back ("t", sync::text (t)); o.members.emplace_back ("v", std::move (v)); return sync::write (o); };
            for (int c = 0; c < 2; ++c) down[c].push_back (msg ("full", hub.full()));
            auto flush = [&] (int c) { JValue o = ctl[(size_t) c]->outgoing(); if (o.type != JValue::Null) up[c].push_back (sync::write (o)); };
            auto serverLocal = [&] { JValue ops = hub.local(); if (! ops.items.empty()) for (auto& d : down) d.push_back (msg ("ops", ops)); };
            auto serverStep = [&] (int c)
            {
                if (up[c].empty()) return;
                JValue m; sync::read (up[c].front(), m); up[c].pop_front();
                serverLocal();
                hub.fromControl (*m.child ("ops"));
                down[1 - c].push_back (msg ("ops", *m.child ("ops")));
                down[c].push_back (msg ("ack", *m.child ("seq")));
            };
            auto clientStep = [&] (int c)
            {
                if (down[c].empty()) return;
                flush (c);
                JValue m; sync::read (down[c].front(), m); down[c].pop_front();
                const std::string t = m.child ("t")->str();
                if (t == "full") ctl[(size_t) c]->full (*m.child ("v"), 0);
                else if (t == "ops") ctl[(size_t) c]->incoming (*m.child ("v"));
                else ctl[(size_t) c]->acked ((uint32_t) m.child ("v")->number());
            };
            for (int c = 0; c < 2; ++c) clientStep (c);
            std::mt19937 r (11);
            const int fdrId = srv.stripIds()[3];
            for (int k = 0; k < 3000; ++k)
            {
                const int c = (int) (r() % 2);
                switch (r() % 8)
                {
                    case 0: case 1: randomEdit (cm[c], r, r() % 4 == 0); flush (c); break;
                    case 2: cm[c].setNum (fdrId, "fdr", (double) (r() % 100) - 90.0); flush (c); break;   // (el mateix fader, des dels dos)
                    case 3: randomEdit (srv, r, false); break;                                          // (el motor: una escena, el MIDI...)
                    case 4: case 5: serverStep (c); break;
                    default: clientStep (c); break;
                }
                if (k % 500 == 0) serverLocal();
            }
            // tot el que queda, fins que no hi hagi res en camí
            for (int round = 0; round < 1000; ++round)
            {
                serverLocal();
                for (int c = 0; c < 2; ++c) { flush (c); while (! up[c].empty()) serverStep (c); }
                for (int c = 0; c < 2; ++c) while (! down[c].empty()) clientStep (c);
                if (up[0].empty() && up[1].empty() && down[0].empty() && down[1].empty()) break;
            }
            const bool same0 = sameShow (srv, cm[0]), same1 = sameShow (srv, cm[1]);
            CHECK (same0 && same1 && ! ctl[0]->waiting() && ! ctl[1]->waiting(),
                   "3000 passos (dos controls i el motor canviant alhora, també el mateix fader): els dos controls acaben igual que el motor (%d tires)", (int) srv.stripIds().size());
        }

        // El mateix valor des de dos controls a la vegada: guanya el que arriba l'últim al motor, a tots
        {
            Model srv; srv.newScene (2);
            Model a, b; a.load (srv.save()); b.load (srv.save());
            sync::Hub hub (srv);
            sync::Control ca (a), cb (b);
            ca.full (hub.full(), 0); cb.full (hub.full(), 0);
            const int ch = srv.stripIds()[1];
            a.setNum (ch, "fdr", -10); b.setNum (ch, "fdr", -20);
            JValue ma = ca.outgoing(), mb = cb.outgoing();
            hub.local(); hub.fromControl (*ma.child ("ops"));             // (arriba la d'A)
            hub.local(); hub.fromControl (*mb.child ("ops"));             // (i després la de B)
            cb.incoming (*ma.child ("ops"));                              // B rep la d'A abans de l'ack de la seva: no la posa
            CHECK (b.getNum (ch, "fdr") == -20, "un control no es mou amb el que arriba d'un altre mentre el seu encara no és confirmat");
            cb.acked (1);
            ca.acked (1); ca.incoming (*mb.child ("ops"));                // (A rep el seu ack i després la de B, com ho envia el motor)
            CHECK (srv.getNum (ch, "fdr") == -20 && a.getNum (ch, "fdr") == -20 && b.getNum (ch, "fdr") == -20, "tots acaben amb el de B (l'últim al motor)");
        }

        // Rendiment (informatiu): un fader en un xou de 128 canals amb 16 busos i una escena
        {
            Model m; m.newScene (128);
            for (int k = 0; k < 16; ++k) m.addStrip (Kind::Bus, true);
            for (int k = 0; k < 20; ++k) mixer::scenes::addSong (m, "E", "P");
            sync::Mirror mm (m);
            const int ch = m.stripIds()[5];
            const auto t0 = std::chrono::steady_clock::now();
            for (int k = 0; k < 200; ++k) { m.setNum (ch, "fdr", -(double) (k % 50)); mm.take(); }
            const double us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count() / 200.0;
            std::printf ("       moure un fader amb 144 tires i 20 escenes: %.0f us per canvi (comparar i fer les ops)\n", us);
        }
    }

    std::printf ("--- Rendiment (informatiu) ---\n");
    {
        Model m; m.newScene (128);
        for (int k = 0; k < 16; ++k) m.addStrip (Kind::Bus, true);
        for (int id : m.stripIds())
            if (m.kind (id) == Kind::Channel) { m.setFlag (id, "dyn/on", true); m.setFlag (id, "gate/on", true); }
        const int N = 512;
        Card c (N, 128, 2);
        for (auto& v : c.in) for (size_t i = 0; i < v.size(); ++i) v[i] = 0.1f * (float) std::sin (0.01 * (double) i);
        auto time = [&] (TaskRunner* r)
        {
            Engine e; e.prepare (96000); e.setRunner (r); e.publish (m.state());
            c.run (e, 10);
            const auto t0 = std::chrono::steady_clock::now();
            const int blocks = 96000 * 2 / N;
            c.run (e, blocks);
            const double t = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            return 100.0 * t / (blocks * (double) N / 96000.0);
        };
        const double serial = time (nullptr);
        const int hw = (int) std::max (2u, std::thread::hardware_concurrency());
        TaskPool pool (std::min (hw - 1, 7));
        const double par = time (&pool);
        std::printf ("       128 canals (GATE i COMP), 16 busos a 96 kHz, buffer 512: %.1f %% en un fil, %.1f %% amb %d fils\n", serial, par, pool.workers() + 1);
    }

    std::printf (failures == 0 ? "TOT CORRECTE\n" : "HI HA ERRORS (%d)\n", failures);
    return failures == 0 ? 0 : 1;
}
