// Escolta.h - Reconèixer què entra per cada canal amb el classificador de sons del sistema. Al Mac, SoundAnalysis (el
// classificador d'Apple, macOS 12 o més; el fa anar el Neural Engine): Escolta.mm. A la resta, encara res (available()
// és false). Què se'n fa (l'instrument, el nom, el color, el LO CUT): core/mixer/Recon.h.
//
// feed() copia el so i el passa a una cua a part (el classificador no es crida mai des del fil d'àudio ni des del de
// missatges): un analitzador per canal, a trossos d'1,5 s amb la meitat de solapament.
#pragma once
#include "mixer/Recon.h"
#include <memory>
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
    // Torna a començar: oblida el que ha sentit
    void reset();
    // (les proves) Espera que s'hagi analitzat tot el que s'ha donat (i acaba les finestres a mitges)
    void finish();
    // Què és cada canal, ara
    struct Result
    {
        int id = 0;
        mixer::recon::Guess guess;
        float secs = 0.0f, peakDb = -120.0f;                     // quant ha sonat i el nivell més alt (Listener)
        mixer::recon::Bands bands {};
        std::vector<std::pair<std::string, float>> top;          // les etiquetes més altes (les 5 primeres)
        std::vector<mixer::pq::Band> eq;                         // l'EQ de partida (Recon.h, eqFor)
    };
    std::vector<Result> results() const;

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
inline void Escolta::finish() {}
inline std::vector<Escolta::Result> Escolta::results() const { return {}; }
#endif
