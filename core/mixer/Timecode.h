// mixer/Timecode.h - El codi de temps que fa passar les sub-escenes (Scenes.h): LTC (l'àudio del timecode per una
// entrada de la targeta), MTC (MIDI Time Code) i el GO del MIDI Show Control. Sense JUCE.
//
//   Time        hh:mm:ss:ff i la freqüència (24, 25, 29,97 DF, 30). key(): per ordenar, sense dependre de la freqüència
//   toFrames / fromFrames / add   els fotogrames des de les 00:00:00:00 (amb el drop-frame de 29,97)
//   parse / text                   "01:02:03:04" (o "01:02:03" i "01:02:03;04")
//   LtcReader   el lector d'LTC: va al fil d'àudio (sense memòria nova ni bloquejos) i deixa l'últim fotograma en un
//               atòmic (pack / unpack, amb un comptador que puja a cada fotograma)
//   MtcReader   els quarts de fotograma (F1 xx) i el fotograma sencer (F0 7F .. 01 01 hh mm ss ff F7)
//   mscGo       un GO del MIDI Show Control (F0 7F dev 02 fmt 01 [cue] [00 llista] F7): el número de cue ("3.2")
//   ltcBits     els 80 bits d'un fotograma (amb el bit de correcció de polaritat)
//   LtcWriter   el generador d'LTC del fil d'àudio (el fa servir el plugin plugins/ltcgen/)
//   ltcSignal   un generador d'LTC (per a les proves)
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace mixer::tc {

enum Rate { R24 = 0, R25 = 1, R2997DF = 2, R30 = 3 };          // (els mateixos números que l'MTC)
inline int nominal (int rate) { return rate == R24 ? 24 : rate == R25 ? 25 : 30; }
inline const char* rateName (int rate) { return rate == R24 ? "24" : rate == R25 ? "25" : rate == R2997DF ? "29,97 DF" : "30"; }

struct Time
{
    int h = 0, m = 0, s = 0, f = 0;
    int rate = R25;
    // Per ordenar: les hores d'una sub-escena i les del timecode, encara que no siguin de la mateixa freqüència
    int64_t key() const { return (int64_t) ((h * 60 + m) * 60 + s) * 100 + f; }
    bool operator== (const Time& o) const { return h == o.h && m == o.m && s == o.s && f == o.f && rate == o.rate; }
};

// Els fotogrames des de les 00:00:00:00. A 29,97 DF, cada minut se salten els fotogrames 0 i 1, menys els minuts 0,
// 10, 20...: 17.982 fotogrames cada 10 minuts.
inline int64_t toFrames (const Time& t)
{
    const int fps = nominal (t.rate);
    int64_t n = ((int64_t) (t.h * 60 + t.m) * 60 + t.s) * fps + t.f;
    if (t.rate == R2997DF) { const int64_t mins = t.h * 60 + t.m; n -= 2 * (mins - mins / 10); }
    return n;
}
inline int64_t framesPerDay (int rate) { return rate == R2997DF ? 24 * 6 * 17982 : (int64_t) 24 * 3600 * nominal (rate); }
inline Time fromFrames (int64_t n, int rate)
{
    const int fps = nominal (rate);
    const int64_t day = framesPerDay (rate);
    n = ((n % day) + day) % day;
    if (rate == R2997DF)
    {
        const int64_t d = n / 17982, r = n % 17982;
        n += 18 * d + (r > 1 ? 2 * ((r - 2) / 1798) : 0);
    }
    Time t;
    t.rate = rate;
    t.f = (int) (n % fps); n /= fps;
    t.s = (int) (n % 60); n /= 60;
    t.m = (int) (n % 60); n /= 60;
    t.h = (int) (n % 24);
    return t;
}
inline Time add (const Time& t, int frames) { return fromFrames (toFrames (t) + frames, t.rate); }

inline std::string text (const Time& t)
{
    char b[16];
    std::snprintf (b, sizeof b, "%02d:%02d:%02d%c%02d", t.h, t.m, t.s, t.rate == R2997DF ? ';' : ':', t.f);
    return b;
}
// "01:02:03:04", "1:2:3:4", "01:02:03;04", "01.02.03.04" o "01:02:03" (fotograma 0). false si no és una hora
inline bool parse (const std::string& s, Time& out)
{
    int v[4] = { 0, 0, 0, 0 }, n = 0;
    bool inNum = false;
    for (char c : s)
    {
        if (c >= '0' && c <= '9')
        {
            if (! inNum) { if (n == 4) return false; inNum = true; ++n; }
            v[n - 1] = v[n - 1] * 10 + (c - '0');
            if (v[n - 1] > 99) return false;
        }
        else if (c == ':' || c == ';' || c == '.' || c == ',') { if (! inNum) return false; inNum = false; }
        else if (c != ' ') return false;
    }
    if (n < 3) return false;
    Time t;
    t.h = v[0]; t.m = v[1]; t.s = v[2]; t.f = n == 4 ? v[3] : 0;
    if (t.h > 23 || t.m > 59 || t.s > 59 || t.f > 29) return false;
    out = t;
    return true;
}

// L'últim fotograma en un enter de 64 bits (per a un atòmic): f, s, m, h, la freqüència, "n'hi ha" i el comptador
inline uint64_t pack (const Time& t, uint32_t seq)
{
    return (uint64_t) (t.f & 31) | ((uint64_t) (t.s & 63) << 5) | ((uint64_t) (t.m & 63) << 11) | ((uint64_t) (t.h & 31) << 17)
         | ((uint64_t) (t.rate & 3) << 22) | (1ull << 24) | ((uint64_t) seq << 32);
}
inline bool unpack (uint64_t p, Time& t, uint32_t& seq)
{
    if ((p & (1ull << 24)) == 0) return false;
    t.f = (int) (p & 31); t.s = (int) ((p >> 5) & 63); t.m = (int) ((p >> 11) & 63); t.h = (int) ((p >> 17) & 31);
    t.rate = (int) ((p >> 22) & 3);
    seq = (uint32_t) (p >> 32);
    return true;
}

// ---- LTC (SMPTE 12M): 80 bits per fotograma, en bifase (cada bit comença amb un canvi de signe; l'1 en fa un altre
// a la meitat). Els 16 últims són la paraula de sincronia (0011 1111 1111 1101). Es llegeix el signe amb histèresi
// (relativa al pic, que es va oblidant), es mesura el temps entre canvis (llarg: un 0; dos de curts: un 1) i, quan
// arriba la sincronia, es descodifiquen les xifres (BCD). La freqüència surt de quantes mostres fa cada fotograma (i
// el bit de drop-frame). Quan s'acaba de llegir un fotograma ja som al següent: es publica +1.
class LtcReader
{
public:
    void prepare (double sampleRate) { sr = sampleRate > 0 ? sampleRate : 48000.0; reset(); }
    void reset()
    {
        lo = 0; hi = 0; bits = 0; half = false; level = false; peak = 0.0f; count = 0; sinceSync = 0;
        bit = sr / 2000.0;
    }
    // (fil d'àudio) n mostres de l'entrada del timecode
    void process (const float* x, int n)
    {
        if (x == nullptr) return;
        for (int i = 0; i < n; ++i)
        {
            const float v = x[i], a = std::abs (v);
            peak = a > peak ? a : peak * 0.9995f;
            const float th = std::max (0.002f, 0.2f * peak);
            ++count;
            if (sinceSync < (1 << 30)) ++sinceSync;
            if (level ? v < -th : v > th) { level = ! level; edge (count); count = 0; }
            else if (count > (int) (sr / 200.0)) { count = 0; half = false; bits = 0; }   // (5 ms sense canvis: no hi ha senyal)
        }
    }
    std::atomic<uint64_t> out { 0 };                         // l'últim fotograma (pack), o 0
    uint32_t frames() const { return seq; }

private:
    void edge (int len)
    {
        // de 22 a 32 fps, amb marge: un bit fa de sr/2900 a sr/1650 mostres
        const double minHalf = sr / 2900.0 * 0.5 * 0.7, maxBit = sr / 1650.0 * 1.3;
        if (len < minHalf || len > maxBit) { half = false; bits = 0; return; }
        if (len > 0.75 * bit)
        {
            bit = 0.8 * bit + 0.2 * len;
            half = false;                                    // (un curt sense parella: es torna a començar el bit)
            push (0);
        }
        else
        {
            bit = 0.8 * bit + 0.2 * 2.0 * len;
            if (half) { half = false; push (1); }
            else half = true;
        }
    }
    void push (int b)
    {
        lo = (lo >> 1) | ((hi & 1ull) << 63);
        hi = (hi >> 1) | ((uint64_t) b << 15);
        if (bits < 1000) ++bits;
        if (hi == 0xBFFCull && bits >= 80) { frame(); bits = 0; }
    }
    void frame()
    {
        auto bcd = [this] (int pos, int len) { return (int) ((lo >> pos) & ((1ull << len) - 1)); };
        Time t;
        t.f = bcd (0, 4) + 10 * bcd (8, 2);
        const bool drop = ((lo >> 10) & 1) != 0;
        t.s = bcd (16, 4) + 10 * bcd (24, 3);
        t.m = bcd (32, 4) + 10 * bcd (40, 3);
        t.h = bcd (48, 4) + 10 * bcd (56, 2);
        // la freqüència: les mostres d'un fotograma (si n'hi ha hagut un abans), o el bit
        double fps = sr / (80.0 * bit);
        if (sinceSync > sr / 33.0 && sinceSync < sr / 22.0) fps = sr / (double) sinceSync;
        sinceSync = 0;
        t.rate = drop ? R2997DF : fps < 24.5 ? R24 : fps < 27.5 ? R25 : R30;
        if (t.f >= nominal (t.rate) || t.s > 59 || t.m > 59 || t.h > 23) return;
        ++seq;
        out.store (pack (add (t, 1), seq), std::memory_order_release);
    }

    double sr = 48000.0, bit = 24.0;
    uint64_t lo = 0, hi = 0;
    int bits = 0, count = 0, sinceSync = 0;
    bool half = false, level = false;
    float peak = 0.0f;
    uint32_t seq = 0;
};

// ---- MTC: 8 quarts de fotograma (F1 0n..7n) fan una hora sencera, que és de fa dos fotogrames (es publica +2); el
// fotograma sencer (SysEx: quan es localitza), tal qual. Del fil del MIDI.
class MtcReader
{
public:
    void quarter (uint8_t data)
    {
        const int piece = data >> 4, v = data & 15;
        if (piece == 0) { next = 1; nib[0] = v; return; }
        if (piece != next) { next = -1; return; }           // (fora d'ordre o enrere: s'espera la peça 0)
        nib[piece] = v;
        if (++next < 8) return;
        next = -1;
        Time t;
        t.f = nib[0] | (nib[1] & 1) << 4;
        t.s = nib[2] | (nib[3] & 3) << 4;
        t.m = nib[4] | (nib[5] & 3) << 4;
        t.h = nib[6] | (nib[7] & 1) << 4;
        t.rate = (nib[7] >> 1) & 3;
        publish (t, 2);
    }
    // Un SysEx sencer (amb F0 i F7). Torna true si era un fotograma sencer de l'MTC
    bool sysex (const uint8_t* d, int n)
    {
        if (n < 10 || d[0] != 0xF0 || d[1] != 0x7F || d[3] != 0x01 || d[4] != 0x01) return false;
        Time t;
        t.rate = (d[5] >> 5) & 3; t.h = d[5] & 31; t.m = d[6] & 63; t.s = d[7] & 63; t.f = d[8] & 31;
        publish (t, 0);
        return true;
    }
    std::atomic<uint64_t> out { 0 };

private:
    void publish (const Time& t, int ahead)
    {
        if (t.f >= nominal (t.rate) || t.s > 59 || t.m > 59 || t.h > 23) return;
        ++seq;
        out.store (pack (add (t, ahead), seq), std::memory_order_release);
    }
    int nib[8] = {};
    int next = -1;
    uint32_t seq = 0;
};

// ---- MIDI Show Control: GO (ordre 01). Torna true si ho és; cue: el número ("3", "3.2"; buit: el següent)
inline bool mscGo (const uint8_t* d, int n, std::string& cue)
{
    if (n < 6 || d[0] != 0xF0 || d[1] != 0x7F || d[3] != 0x02 || d[5] != 0x01) return false;
    cue.clear();
    for (int i = 6; i < n && d[i] != 0x00 && d[i] != 0xF7; ++i)
        if ((d[i] >= '0' && d[i] <= '9') || d[i] == '.') cue += (char) d[i];
    return true;
}

// ---- Els 80 bits d'un fotograma d'LTC (SMPTE 12M), en l'ordre que surten: les xifres BCD, el drop-frame (bit 10),
// els bits d'usuari (8 xifres de 4 bits, als bits 4, 12, 20... ; 0: cap) i la sincronia. El bit de correcció de
// polaritat (el 27; a 25 fps, el 59) fa que hi hagi un nombre parell d'uns: cada fotograma té un nombre parell de
// canvis i tots comencen amb el mateix signe.
inline void ltcBits (const Time& t, uint8_t b[80], uint32_t user = 0)
{
    for (int i = 0; i < 80; ++i) b[i] = 0;
    auto put = [b] (int at, int v, int n) { for (int i = 0; i < n; ++i) b[at + i] = (uint8_t) ((v >> i) & 1); };
    put (0, t.f % 10, 4); put (8, t.f / 10, 2); b[10] = t.rate == R2997DF;
    put (16, t.s % 10, 4); put (24, t.s / 10, 3);
    put (32, t.m % 10, 4); put (40, t.m / 10, 3);
    put (48, t.h % 10, 4); put (56, t.h / 10, 2);
    for (int k = 0; k < 8; ++k) put (4 + 8 * k, (int) ((user >> (4 * k)) & 15), 4);
    put (64, 0xBFFC, 16);
    int ones = 0;
    for (int i = 0; i < 80; ++i) ones += b[i];
    if (ones & 1) b[t.rate == R25 ? 59 : 27] = 1;
}

// La velocitat de veritat (fotogrames per segon): 29,97 DF, i les altres amb "pull" (x 1000/1001: 23,976 i 29,97 ND)
inline double speed (int rate, bool pull = false)
{
    if (rate == R2997DF) return 30000.0 / 1001.0;
    return pull ? nominal (rate) * 1000.0 / 1001.0 : (double) nominal (rate);
}

// ---- El generador d'LTC del fil d'àudio (sense memòria nova ni bloquejos). El so és una funció de la posició (en
// fotogrames des de les 00:00:00:00, amb decimals): com que cada fotograma comença amb el mateix signe, es pot saltar
// a qualsevol lloc (el DAW localitza, l'hora del dia es corregeix) i la bifase no es trenca. Els flancs no són
// verticals: cada mostra és la mitjana del senyal ideal en els últims 31 µs (o una mostra, si és més llarga), que fa
// la pujada de 25 µs (10-90 %) que demana la norma i treu l'aliàsing d'un quadrat pur.
class LtcWriter
{
public:
    void prepare (double sampleRate) { sr = sampleRate > 0 ? sampleRate : 48000.0; cached = -1; }
    void setRate (int r, bool p = false) { if (r != rate || p != pull) { rate = r; pull = p; cached = -1; } }
    void setUserBits (uint32_t u) { if (u != user) { user = u; cached = -1; } }
    int getRate() const { return rate; }
    bool getPull() const { return pull; }
    double fps() const { return speed (rate, pull); }
    double framesPerSample() const { return fps() / sr; }

    // n mostres des de la posició pos (fotogrames), amb amplitud a. Torna la posició de la mostra següent
    double render (float* out, int n, double pos, float a)
    {
        const double step = framesPerSample();
        const double w = std::max (1.0 / sr, 31.25e-6) * fps();        // (la finestra de la mitjana, en fotogrames)
        for (int i = 0; i < n; ++i) out[i] = a * value (pos + i * step, w);
        return pos + n * step;
    }
    // La mostra a la posició pos (fotogrames): de -1 a 1 (per a les proves)
    float valueAt (double pos) { return value (pos, std::max (1.0 / sr, 31.25e-6) * fps()); }

private:
    float value (double x, double w)
    {
        const double fl = std::floor (x);
        const int64_t n = (int64_t) fl;
        if (n != cached) load (n);
        const double bp = (x - fl) * 80.0;
        const int k = std::min (79, (int) bp);
        const bool mid = b[k] && bp - k >= 0.5;
        // canvis fins aquí: el de l'inici de cada bit (k + 1), el de la meitat dels uns d'abans i, potser, el d'aquest
        const int changes = k + 1 + ones[k] + (mid ? 1 : 0);
        const float lvl = (changes & 1) ? -1.0f : 1.0f;
        const double last = fl + ((double) k + (mid ? 0.5 : 0.0)) / 80.0;   // (l'últim canvi)
        const double since = x - last;
        if (since >= w) return lvl;
        return (float) (lvl * (since - (w - since)) / w);               // (dins la finestra: la mitjana dels dos costats)
    }
    void load (int64_t n)
    {
        cached = n;
        ltcBits (fromFrames (n, rate), b, user);
        int c = 0;
        for (int i = 0; i < 80; ++i) { ones[i] = (uint8_t) c; c += b[i]; }
    }

    double sr = 48000.0;
    int rate = R25;
    bool pull = false;
    uint32_t user = 0;
    int64_t cached = -1;
    uint8_t b[80] = {}, ones[80] = {};
};

// ---- Un generador d'LTC (per a les proves): "frames" fotogrames des de "t", en bifase, amb amplitud a (negativa:
// la fase girada). Acaba amb el canvi que començaria el fotograma següent (el lector necessita veure on acaba l'últim
// bit). Quadrat pur i independent de LtcWriter (només en comparteix els bits).
inline std::vector<float> ltcSignal (Time t, int frames, double sr, float a)
{
    std::vector<float> out;
    const double perBit = sr / (speed (t.rate) * 80.0);
    double pos = 0.0;
    float lvl = a;
    for (int k = 0; k < frames; ++k, t = add (t, 1))
    {
        uint8_t b[80];
        ltcBits (t, b);
        for (int i = 0; i < 80; ++i)
        {
            lvl = -lvl;                                                   // (cada bit comença amb un canvi)
            const double end = pos + perBit, mid = pos + perBit * 0.5;
            while ((double) out.size() < end)
            {
                if (b[i] && (double) out.size() >= mid && (double) out.size() - 1.0 < mid) lvl = -lvl;   // (l'1: un altre a la meitat)
                out.push_back (lvl);
            }
            pos = end;
        }
    }
    lvl = -lvl;
    for (int i = 0; i < (int) perBit; ++i) out.push_back (lvl);
    return out;
}

} // namespace mixer::tc
