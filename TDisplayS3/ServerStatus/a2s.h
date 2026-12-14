// Minimal Steam A2S query client (A2S_INFO + A2S_PLAYER), incl. challenge
// handling and split-packet reassembly. Works with ARK, Conan Exiles, Atlas,
// and other Source/Steam dedicated servers.
#pragma once

#include <Arduino.h>
#include <WiFiUdp.h>
#include <vector>

#if ESP_ARDUINO_VERSION_MAJOR >= 3
  #define A2S_UDP_DISCARD(u) (u).clear()
#else
  #define A2S_UDP_DISCARD(u) (u).flush()
#endif

struct A2SInfo {
  String  name, map, folder, game, version;
  uint8_t players = 0, maxPlayers = 0, bots = 0;
  bool    password = false, vac = false;
  char    os = '?';
  uint32_t pingMs = 0;
};

struct A2SPlayer {
  String name;
  int32_t score = 0;
  float   seconds = 0;
};

class A2SClient {
public:
  void begin(uint16_t localPort = 47015) { _udp.begin(localPort); }

  bool queryInfo(IPAddress ip, uint16_t port, A2SInfo& out, uint32_t timeoutMs) {
    uint8_t req[29] = {0xFF, 0xFF, 0xFF, 0xFF, 0x54};
    memcpy(req + 5, "Source Engine Query", 20);  // incl. trailing \0
    size_t reqLen = 25;

    uint32_t rtt = 0;
    int n = exchange(ip, port, req, reqLen, timeoutMs, &rtt);
    if (n >= 9 && _buf[4] == 0x41) {           // S2C_CHALLENGE -> resend with challenge
      memcpy(req + 25, _buf.data() + 5, 4);
      reqLen = 29;
      n = exchange(ip, port, req, reqLen, timeoutMs, &rtt);
    }
    if (n < 6 || _buf[4] != 0x49) return false;

    Reader r(_buf.data() + 5, n - 5);
    r.u8();                       // protocol
    out.name    = r.str();
    out.map     = r.str();
    out.folder  = r.str();
    out.game    = r.str();
    r.u16();                      // app id
    out.players    = r.u8();
    out.maxPlayers = r.u8();
    out.bots       = r.u8();
    r.u8();                       // server type
    out.os       = (char)r.u8();
    out.password = r.u8() != 0;
    out.vac      = r.u8() != 0;
    out.version  = r.str();
    out.pingMs   = rtt;
    return r.ok;
  }

  bool queryPlayers(IPAddress ip, uint16_t port, std::vector<A2SPlayer>& out, uint32_t timeoutMs) {
    uint8_t req[9] = {0xFF, 0xFF, 0xFF, 0xFF, 0x55, 0xFF, 0xFF, 0xFF, 0xFF};
    int n = exchange(ip, port, req, sizeof(req), timeoutMs, nullptr);
    if (n >= 9 && _buf[4] == 0x41) {
      memcpy(req + 5, _buf.data() + 5, 4);
      n = exchange(ip, port, req, sizeof(req), timeoutMs, nullptr);
    }
    if (n < 6 || _buf[4] != 0x44) return false;

    Reader r(_buf.data() + 5, n - 5);
    uint8_t count = r.u8();
    out.clear();
    out.reserve(count);
    for (uint8_t i = 0; i < count && r.ok; i++) {
      A2SPlayer p;
      r.u8();                     // index
      p.name    = r.str();
      p.score   = (int32_t)r.u32();
      p.seconds = r.f32();
      if (!r.ok) break;
      if (p.name.length() == 0) continue;   // ARK lists connecting players without name
      out.push_back(p);
    }
    return true;
  }

private:
  struct Reader {
    const uint8_t* p; size_t n; size_t i = 0; bool ok = true;
    Reader(const uint8_t* p_, size_t n_) : p(p_), n(n_) {}
    uint8_t u8() { if (i + 1 > n) { ok = false; return 0; } return p[i++]; }
    uint16_t u16() { uint16_t a = u8(); return a | (uint16_t(u8()) << 8); }
    uint32_t u32() { uint32_t a = u16(); return a | (uint32_t(u16()) << 16); }
    float f32() { uint32_t v = u32(); float f; memcpy(&f, &v, 4); return f; }
    String str() {
      size_t s = i;
      while (i < n && p[i]) i++;
      if (i >= n) { ok = false; return String(); }
      String out((const char*)p + s);
      i++;
      return out;
    }
  };

  // Sends a request and waits for the reply. Handles Source split packets.
  // Returns the length of the reassembled reply in _buf, or -1 on timeout.
  int exchange(IPAddress ip, uint16_t port, const uint8_t* req, size_t len,
               uint32_t timeoutMs, uint32_t* rtt) {
    while (_udp.parsePacket() > 0) A2S_UDP_DISCARD(_udp);   // drop stale replies

    _udp.beginPacket(ip, port);
    _udp.write(req, len);
    _udp.endPacket();

    std::vector<std::vector<uint8_t>> parts;
    uint8_t received = 0;
    uint8_t pkt[1500];
    uint32_t t0 = millis();

    while (millis() - t0 < timeoutMs) {
      int sz = _udp.parsePacket();
      if (sz <= 0) { delay(2); continue; }
      if (_udp.remoteIP() != ip) { A2S_UDP_DISCARD(_udp); continue; }
      int n = _udp.read(pkt, sizeof(pkt));
      if (n < 5) continue;

      if (pkt[0] == 0xFF && pkt[1] == 0xFF && pkt[2] == 0xFF && pkt[3] == 0xFF) {
        _buf.assign(pkt, pkt + n);
        if (rtt) *rtt = millis() - t0;
        return n;
      }
      // Split packet: FE FF FF FF | id(4) | total(1) | number(1) | size(2) | payload
      if (n >= 12 && pkt[0] == 0xFE && pkt[1] == 0xFF && pkt[2] == 0xFF && pkt[3] == 0xFF) {
        uint8_t total = pkt[8], num = pkt[9];
        if (total == 0 || total > 32 || num >= total) continue;
        if (parts.empty()) parts.resize(total);
        if (parts.size() != total) continue;
        if (parts[num].empty()) received++;
        parts[num].assign(pkt + 12, pkt + n);
        if (received == total) {
          _buf.clear();
          for (auto& p : parts) _buf.insert(_buf.end(), p.begin(), p.end());
          if (rtt) *rtt = millis() - t0;
          return (int)_buf.size();
        }
      }
    }
    return -1;
  }

  WiFiUDP _udp;
  std::vector<uint8_t> _buf;
};
