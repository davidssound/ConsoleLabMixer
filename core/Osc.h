// Osc.h - Codificador/descodificador OSC mínim (header-only, sense dependències)
// Suficient per al protocol X32/M32: tipus i, f, s, b i bundles.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace m32 {

struct OscArg
{
    char type = 'i';          // 'i', 'f', 's', 'b'
    int32_t i = 0;
    float f = 0.0f;
    std::string s;
    std::vector<uint8_t> b;

    static OscArg Int (int32_t v)            { OscArg a; a.type = 'i'; a.i = v; return a; }
    static OscArg Float (float v)            { OscArg a; a.type = 'f'; a.f = v; return a; }
    static OscArg Str (const std::string& v) { OscArg a; a.type = 's'; a.s = v; return a; }

    // Valor numèric sigui quin sigui el tipus (int o float)
    float asFloat() const { return type == 'f' ? f : (type == 'i' ? (float) i : 0.0f); }
    int   asInt()   const { return type == 'i' ? i : (type == 'f' ? (int) (f + (f >= 0 ? 0.5f : -0.5f)) : 0); }
    bool  isNumber() const { return type == 'i' || type == 'f'; }
};

struct OscMessage
{
    std::string address;
    std::vector<OscArg> args;

    OscMessage() = default;
    explicit OscMessage (std::string addr) : address (std::move (addr)) {}
    OscMessage& add (const OscArg& a) { args.push_back (a); return *this; }
};

namespace osc_detail
{
    inline void putPaddedString (std::vector<uint8_t>& out, const std::string& s)
    {
        out.insert (out.end(), s.begin(), s.end());
        out.push_back (0);
        while (out.size() % 4 != 0) out.push_back (0);
    }

    inline void putBE32 (std::vector<uint8_t>& out, uint32_t v)
    {
        out.push_back ((uint8_t) (v >> 24));
        out.push_back ((uint8_t) (v >> 16));
        out.push_back ((uint8_t) (v >> 8));
        out.push_back ((uint8_t) v);
    }

    inline uint32_t getBE32 (const uint8_t* p)
    {
        return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | (uint32_t) p[3];
    }

    // Llegeix una cadena OSC (acabada en 0 i farcida a 4). Retorna false si està mal formada.
    inline bool readString (const uint8_t* data, size_t size, size_t& pos, std::string& out)
    {
        size_t start = pos;
        while (pos < size && data[pos] != 0) ++pos;
        if (pos >= size) return false;
        out.assign ((const char*) data + start, pos - start);
        ++pos;                                   // el 0 final
        pos = (pos + 3) & ~(size_t) 3;           // farciment
        return pos <= size;
    }
}

inline std::vector<uint8_t> encode (const OscMessage& m)
{
    using namespace osc_detail;
    std::vector<uint8_t> out;
    out.reserve (64);
    putPaddedString (out, m.address);

    // Les comandes X32 sense arguments (consultes) poden anar sense type tag,
    // però enviar "," és vàlid i la consola l'accepta.
    std::string tags = ",";
    for (auto& a : m.args) tags += a.type;
    putPaddedString (out, tags);

    for (auto& a : m.args)
    {
        switch (a.type)
        {
            case 'i': putBE32 (out, (uint32_t) a.i); break;
            case 'f': { uint32_t u; std::memcpy (&u, &a.f, 4); putBE32 (out, u); break; }
            case 's': putPaddedString (out, a.s); break;
            case 'b':
                putBE32 (out, (uint32_t) a.b.size());
                out.insert (out.end(), a.b.begin(), a.b.end());
                while (out.size() % 4 != 0) out.push_back (0);
                break;
            default: break;
        }
    }
    return out;
}

// Descodifica un paquet (missatge o bundle). Afegeix els missatges a 'out'.
inline bool decode (const uint8_t* data, size_t size, std::vector<OscMessage>& out, int depth = 0)
{
    using namespace osc_detail;
    if (size < 4 || depth > 8) return false;

    if (size >= 16 && std::memcmp (data, "#bundle", 8) == 0)
    {
        size_t pos = 16;                          // "#bundle\0" + timetag (8 bytes)
        while (pos + 4 <= size)
        {
            uint32_t len = getBE32 (data + pos);
            pos += 4;
            if (len > size - pos) return false;
            if (! decode (data + pos, len, out, depth + 1)) return false;
            pos += len;
        }
        return true;
    }

    if (data[0] == 0) return false;      // la X32 respon a /node amb l'adreça "node", sense barra

    OscMessage m;
    size_t pos = 0;
    if (! readString (data, size, pos, m.address)) return false;

    if (pos >= size) { out.push_back (std::move (m)); return true; }   // sense type tag

    std::string tags;
    if (! readString (data, size, pos, tags) || tags.empty() || tags[0] != ',') return false;

    for (size_t t = 1; t < tags.size(); ++t)
    {
        OscArg a;
        a.type = tags[t];
        switch (a.type)
        {
            case 'i':
                if (pos + 4 > size) return false;
                a.i = (int32_t) getBE32 (data + pos); pos += 4; break;
            case 'f':
            {
                if (pos + 4 > size) return false;
                uint32_t u = getBE32 (data + pos); std::memcpy (&a.f, &u, 4); pos += 4; break;
            }
            case 's':
                if (! readString (data, size, pos, a.s)) return false;
                break;
            case 'b':
            {
                if (pos + 4 > size) return false;
                uint32_t len = getBE32 (data + pos); pos += 4;
                if (len > size - pos) return false;
                a.b.assign (data + pos, data + pos + len);
                pos = (pos + len + 3) & ~(size_t) 3;
                break;
            }
            default:
                return false;                     // tipus no suportat
        }
        m.args.push_back (std::move (a));
    }
    out.push_back (std::move (m));
    return true;
}

} // namespace m32
