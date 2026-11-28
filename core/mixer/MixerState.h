// mixer/MixerState.h - L'estat del Console Lab Mixer que fa servir el motor (MixerEngine.h): les tires (canals,
// busos, matrius i mains: totes iguals, tantes com calgui), els envios entre tires (graf lliure, sense bucles) i les
// sortides físiques i el monitor (solo). El fa el model (MixerModel.h) a partir de l'escena (JSON).
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "../wingfx/Common.h"                       // NativeCfg
#include "../../fxkit/dyn/DynKit.h"                // els models de dinàmica que fa sonar fxkit (WAVE, SPLTD-C)
#include "ProEq.h"                                  // l'EQ (la Pro-Q 3)

namespace mixer {

enum class Kind { Channel = 0, Bus, Matrix, Main };
inline const char* kindKey (Kind k) { return k == Kind::Channel ? "ch" : k == Kind::Bus ? "bus" : k == Kind::Matrix ? "mtx" : "main"; }
inline Kind kindOf (const std::string& s) { return s == "bus" ? Kind::Bus : s == "mtx" ? Kind::Matrix : s == "main" ? Kind::Main : Kind::Channel; }

// On es pren el senyal d'una tira (per a un envio o una sortida directa)
enum Tap { TapInput = 0,                            // després del guany d'entrada i la fase (abans del processat)
           TapPre = 1,                              // abans del mute i del fader (després dels inserts)
           TapPost = 2 };                           // després del fader i el pan (sempre L/R)
inline const char* tapKey (int t) { return t == TapInput ? "in" : t == TapPre ? "pre" : "post"; }
inline int tapOf (const std::string& s) { return s == "in" ? TapInput : s == "pre" ? TapPre : TapPost; }

// Un processador d'insert (un plugin extern, que allotja l'app). Es crida des del fil d'àudio.
class InsertProcessor
{
public:
    virtual ~InsertProcessor() = default;
    // R = nullptr: tira mono
    virtual void process (float* L, float* R, int n) = 0;
    virtual int latency() const = 0;                 // mostres
};

struct SendCfg  { int to = -1; bool on = true; float lvl = 0.0f; int tap = TapPost; float pan = 0.0f; };
struct DynSlotCfg
{
    std::string mdl;                                 // codi del model (wingdyn/ o un circuit de Console Lab)
    bool on = false, emulated = false;
    wing::NativeCfg cfg;
    fxkit::dyn::Cfg kit;                             // kit.kind != 0: el fa sonar fxkit::dyn (no el NativeChain)
    std::shared_ptr<InsertProcessor> proc;           // mdl "PLUGIN": el plugin del lloc (nullptr: no s'ha pogut obrir)
};
struct InsertCfg
{
    bool on = true;
    std::shared_ptr<InsertProcessor> proc;           // nullptr: el lloc és buit o el plugin no s'ha pogut obrir
};

constexpr float kMaxDelayMs = 500.0f;               // el DELAY de les tires, com a molt (~170 m)

struct StripCfg
{
    int id = 0;
    Kind kind = Kind::Channel;
    std::string name;
    bool stereo = false;
    int inL = -1, inR = -1;                          // entrades físiques (canals; -1 = cap)
    float trim = 0.0f;
    bool inv = false;
    bool lc = false, hc = false;
    float lcf = 80.0f, hcf = 18000.0f;
    DynSlotCfg gate, dyn;                            // GATE (abans de l'EQ) i COMP (després)
    bool eqOn = true;
    std::vector<pq::Band> eq;                        // l'EQ (ProEq.h: la Pro-Q 3), fins a pq::kMaxBands
    std::vector<InsertCfg> ins;                      // després del COMP, abans del fader
    bool dlyOn = false;                              // DELAY: després dels inserts, abans del pre-fader (no es compensa)
    float dlyMs = 0.0f;                              // 0..kMaxDelayMs
    bool mute = false;
    float fdr = 0.0f, pan = 0.0f;
    std::vector<SendCfg> sends;
    std::string sig;                                 // el que afecta el processat (si no canvia, no es reconfigura)
};

// El monitor (cascos / falca de l'operador) té aquest id: una sortida física amb strip = kMonitorId hi treu el monitor
constexpr int kMonitorId = -2;

struct OutCfg { int phys = 0; int strip = -1; int tap = TapPost; int side = 0; };   // side: 0 = L, 1 = R

// Monitor: la suma del que s'escolta (les tires amb SOLO, o la font quan no n'hi ha cap), amb el nivell, el DIM i el MONO
struct MonSrc { int strip = -1; int tap = TapPost; };
struct MonCfg
{
    std::vector<MonSrc> src;                         // PFL = TapPre, AFL = TapPost
    float lvl = 0.0f;                                // dB
    bool dim = false, mono = false;
    float dimDb = -20.0f;
};

struct MixState
{
    std::vector<StripCfg> strips;
    std::vector<OutCfg> outs;
    MonCfg mon;
};

} // namespace mixer
