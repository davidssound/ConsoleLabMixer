// Escolta.h - Reconèixer què entra per cada canal amb el classificador de sons del sistema. Al Mac, SoundAnalysis (el
// classificador d'Apple, macOS 12 o més; el fa anar el Neural Engine): Escolta.mm. A la resta, encara res (available()
// és false). Què se'n fa (l'instrument, el nom, el color, el LO CUT): core/mixer/Recon.h.
//
// feed() copia el so i el passa a una cua a part (el classificador no es crida mai des del fil d'àudio ni des del de
// missatges): un analitzador per canal, a trossos d'1,5 s amb la meitat de solapament.
#pragma once
#include "mixer/Recon.h"
#include <map>
#include <memory>
#include <string>
#include <vector>

class Escolta
{
public:
    Escolta();
    ~Escolta();
    // Si n'hi ha (Mac, macOS 12 o més)
    static bool available();
    // (sempre el mateix fil) El so d'un canal, mono, a fs. Es copia: el classificador hi treballa en una altra cua
    void feed (int id, const float* x, int n, double fs);
    // Torna a començar: oblida el que ha sentit (tot, o un canal: p. ex. si li han canviat el TRIM)
    void reset();
    void reset (int id);
    // L'instrument d'un canal, triat a mà (Recon.h, la clau; "": el que se sent): el resultat el dona per bo (why
    // "triat", també si no sona) i hi fa les propostes (EQ, COMP, GATE). No s'oblida amb reset; forgetFixed: tots
    // key "?": com se sent, encara que el nom del canal digui un instrument (setNames)
    void fix (int id, const std::string& key);
    void forgetFixed();
    // L'instrument que diu el nom de cada canal (id -> clau: Recon.h, keyFromName; els que no en diuen cap, fora): el
    // resultat el dona per bo (why "nom") i hi fa les propostes, com un de triat (un de triat hi mana). Un canal que s'ha
    // anomenat (a Reconeix les entrades o a mà) ja no canvia d'instrument mentre se l'escolta. No s'oblida amb reset
    void setNames (const std::map<int, std::string>& keys);
    // L'estil de l'EQ de partida i del LO CUT (el perfil de la mescla del control: Recon.h, eqStyles; "": les receptes
    // tal com són). No s'oblida amb reset
    void setStyle (const std::string& profile);
    // (les proves) Espera que s'hagi analitzat tot el que s'ha donat (i acaba les finestres a mitges)
    void finish();
    // Torna a fer el resultat (a la cua: el compressor es simula, i costa) amb el que s'ha sentit fins ara; wait: espera
    // que estigui fet
    void update (bool wait = false);
    // Què és cada canal: l'últim resultat que s'ha fet (update)
    struct Result
    {
        int id = 0;
        mixer::recon::Guess guess;                               // l'instrument (el triat, el del nom o el que se sent)
        mixer::recon::Guess sense;                               // el que se sent (amb els triats, sense els noms)
        float secs = 0.0f, peakDb = -120.0f;                     // quant ha sonat i el nivell més alt (Listener)
        mixer::recon::Bands bands {};
        std::vector<std::pair<std::string, float>> top;          // les etiquetes més altes (les 5 primeres)
        // la proposta (també si no se sap què és, amb les receptes genèriques; si no sona, res)
        float lc = 0.0f;                                         // el LO CUT de partida (Hz; 0: no se sap què és; lcFor, amb l'estil)
        std::vector<mixer::pq::Band> eq;                         // l'EQ de partida (Recon.h, eqFor, amb l'estil)
        mixer::recon::CompPlan comp;                             // el COMP de partida (compFor, amb el LO CUT i l'EQ)
        mixer::recon::GatePlan gate;                             // el GATE de partida (gateFor)
        float kw = 0.0f;                                         // (la mescla) el que hi afegeix la ponderació K
    };
    std::vector<Result> results() const;

    // Guardar el so d'un canal (els últims kKeepSecs; es perd amb reset): plan() hi fa passar el LO CUT i l'EQ de debò
    // per calcular-hi el COMP. Només els dels AUTO (la finestra, amb tots els canals, en faria massa)
    static constexpr double kKeepSecs = 12.0;
    void keep (int id, bool on);
    // El pla d'un canal, ara mateix (espera la cua: el fil de missatges, quan un AUTO ja ha sentit prou): amb el que n'ha
    // sentit, l'instrument (key; "": no se sap, les receptes genèriques), el LO CUT d'ara (Hz; 0: apagat) i l'EQ amb què
    // es calcula el COMP (eqNow; ownEq: la que proposa el pla, perquè també s'aplica). Si se n'ha guardat el so (keep),
    // el COMP es calcula amb el so filtrat; si no, amb l'estimació (filterChange)
    struct Plan
    {
        bool ok = false;
        float secs = 0.0f, peak = -120.0f;                       // quant ha sonat i el pic dels moments forts
        std::vector<mixer::pq::Band> eq;
        mixer::recon::CompPlan comp;
        mixer::recon::GatePlan gate;
    };
    Plan plan (int id, const std::string& key, float lcHz, const std::vector<mixer::pq::Band>& eqNow, bool ownEq);

    struct Impl;                                       // (Escolta.mm)
private:
    std::unique_ptr<Impl> impl;
};

#if ! defined (__APPLE__)
struct Escolta::Impl {};
inline Escolta::Escolta() = default;
inline Escolta::~Escolta() = default;
inline bool Escolta::available() { return false; }
inline void Escolta::feed (int, const float*, int, double) {}
inline void Escolta::reset() {}
inline void Escolta::reset (int) {}
inline void Escolta::fix (int, const std::string&) {}
inline void Escolta::forgetFixed() {}
inline void Escolta::setNames (const std::map<int, std::string>&) {}
inline void Escolta::setStyle (const std::string&) {}
inline void Escolta::keep (int, bool) {}
inline void Escolta::finish() {}
inline void Escolta::update (bool) {}
inline Escolta::Plan Escolta::plan (int, const std::string&, float, const std::vector<mixer::pq::Band>&, bool) { return {}; }
inline std::vector<Escolta::Result> Escolta::results() const { return {}; }
#endif
