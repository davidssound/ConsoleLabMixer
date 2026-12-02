// WinAdreces.cpp - Windows: les adreces IPv4 d'aquest ordinador (clink::ownAddresses, Link.h) i el seu nom a la xarxa
// (clink::networkName). JUCE, a Windows, hi barreja les adreces de multidifusió (224.0.0.1, 224.0.0.251,
// 239.255.255.250...) i les de les connexions que no estan connectades; aquí es miren les connexions de debò. A part de
// la resta: <windows.h> hi porta macros que hi topen.
// Només es compila a Windows (CMakeLists.txt).

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <cstdint>
#include <string>
#include <vector>

// all: totes les de les connexions que estan connectades (per saber si una adreça és d'aquest ordinador). Si no, les que
// es mostren: si n'hi ha de targetes de xarxa de debò, només aquestes (no les de les màquines virtuals: VMware,
// VirtualBox, Hyper-V...); primer, les que tenen porta d'enllaç (la xarxa de casa o de l'escenari)
std::vector<std::string> winAdreces (bool all)
{
    std::vector<std::uint64_t> buf;                         // (IP_ADAPTER_ADDRESSES vol 8 bytes d'alineació)
    ULONG size = 16 * 1024, r = ERROR_BUFFER_OVERFLOW;
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS;
    for (int tries = 0; tries < 4 && r == ERROR_BUFFER_OVERFLOW; ++tries)
    {
        buf.assign ((size + 7) / 8, 0);
        r = GetAdaptersAddresses (AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*> (buf.data()), &size);
    }
    if (r != NO_ERROR) return {};

    struct Found { std::string ip; bool hardware, gateway; };
    std::vector<Found> found;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*> (buf.data()); a != nullptr; a = a->Next)
    {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL) continue;
        MIB_IF_ROW2 row {};
        row.InterfaceLuid = a->Luid;
        const bool hardware = GetIfEntry2 (&row) == NO_ERROR && row.InterfaceAndOperStatusFlags.HardwareInterface;
        for (auto* u = a->FirstUnicastAddress; u != nullptr; u = u->Next)
        {
            if (u->Address.lpSockaddr == nullptr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
            if (u->DadState != IpDadStatePreferred) continue;      // (encara a mig configurar, o repetida a la xarxa)
            const auto* b = reinterpret_cast<const unsigned char*> (&reinterpret_cast<const sockaddr_in*> (u->Address.lpSockaddr)->sin_addr);
            if (b[0] == 0 || b[0] == 127 || b[0] >= 224) continue;
            found.push_back ({ std::to_string (b[0]) + "." + std::to_string (b[1]) + "." + std::to_string (b[2]) + "." + std::to_string (b[3]),
                               hardware, a->FirstGatewayAddress != nullptr });
        }
    }
    bool anyHardware = false;
    for (const auto& f : found) anyHardware = anyHardware || f.hardware;
    std::vector<std::string> out;
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& f : found)
            if (f.gateway == (pass == 0) && (all || f.hardware || ! anyHardware)) out.push_back (f.ip);
    return out;
}

// El nom d'aquest ordinador a la xarxa local, sense ".local" (Link.h: clink::networkName). Windows 10 i 11 l'anuncien
// sols per mDNS (el servei Client DNS: el nom de l'equip). Buit si l'mDNS s'ha apagat (EnableMDNS = 0: a les directives
// o a la configuració del Client DNS): el nom no serviria.
std::string winNomXarxa()
{
    for (const wchar_t* key : { L"SOFTWARE\\Policies\\Microsoft\\Windows NT\\DNSClient", L"SYSTEM\\CurrentControlSet\\Services\\Dnscache\\Parameters" })
    {
        DWORD v = 1, sz = sizeof (v);
        if (RegGetValueW (HKEY_LOCAL_MACHINE, key, L"EnableMDNS", RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS && v == 0) return {};
    }
    wchar_t name[256] = {};
    DWORD len = 255;
    if (! GetComputerNameExW (ComputerNameDnsHostname, name, &len) || len == 0) return {};
    char out[512] = {};
    const int n = WideCharToMultiByte (CP_UTF8, 0, name, (int) len, out, (int) sizeof (out) - 1, nullptr, nullptr);
    return n > 0 ? std::string (out, (size_t) n) : std::string();
}
