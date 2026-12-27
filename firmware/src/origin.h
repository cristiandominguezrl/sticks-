// Who may talk to a stick: the app it serves, the iPhone app, and programs on the same network.
// A browser says which page a request comes from (Origin) and which name it asked for (Host).
// A page from somewhere else on the internet is turned away, so it can't read or change the sticks
// of whoever happens to have it open. Programs that are not browsers send no Origin and pass.
#pragma once

#include <ctype.h>
#include <string.h>
#include <strings.h>

namespace origin {

// "Sticks.local:80" -> "sticks.local". False when it does not fit.
inline bool nameOf(const char* hostport, char* out, size_t n) {
  size_t i = 0;
  for (; hostport[i] && hostport[i] != ':' && hostport[i] != '/'; i++) {
    if (i + 1 >= n) return false;
    out[i] = (char)tolower((unsigned char)hostport[i]);
  }
  out[i] = 0;
  return i > 0;
}

// Four numbers with dots, each 0 to 255.
inline bool ip4(const char* s, int part[4]) {
  for (int k = 0; k < 4; k++) {
    if (!isdigit((unsigned char)*s)) return false;
    int v = 0, digits = 0;
    while (isdigit((unsigned char)*s)) { v = v * 10 + (*s++ - '0'); if (++digits > 3) return false; }
    if (v > 255) return false;
    part[k] = v;
    if (k < 3) { if (*s != '.') return false; s++; }
  }
  return *s == 0;
}

// An address only a home or venue network hands out, or this device itself.
inline bool privateIp(const char* name) {
  int p[4];
  if (!ip4(name, p)) return false;
  return p[0] == 10 || p[0] == 127 || (p[0] == 172 && p[1] >= 16 && p[1] <= 31) ||
         (p[0] == 192 && p[1] == 168) || (p[0] == 169 && p[1] == 254);
}

inline bool endsWith(const char* s, const char* tail) {
  size_t a = strlen(s), b = strlen(tail);
  return a >= b && !strcmp(s + a - b, tail);
}

// A name that only resolves on the network the stick is on.
inline bool nearName(const char* name) {
  return !strcmp(name, "localhost") || (endsWith(name, ".local") && strlen(name) > 6);
}

// The name a request asked for. On a router a stick is reached by its address or by a .local name.
// Any other name means a page on the internet pointed its own name at the stick.
// ownNetwork: the stick's setup network or the set's own network, where a phone asks for all sorts
// of names and every one of them is the stick.
inline bool hostOk(const char* host, bool ownNetwork) {
  if (ownNetwork || !host || !host[0]) return true;
  char name[64];
  int p[4];
  if (!nameOf(host, name, sizeof(name))) return false;
  return ip4(name, p) || nearName(name);
}

// The page a request comes from. "" or none: not a browser, or the stick's own page asking for a
// file. Allowed: the page the stick itself served (same name as Host), a page on the same network
// (another stick, a games program, Home Assistant), and the iPhone app.
inline bool originOk(const char* from, const char* host) {
  if (!from || !from[0]) return true;
  if (!strcmp(from, "sticks://app")) return true;
  if (strncmp(from, "http://", 7) && strncmp(from, "https://", 8)) return false;
  bool plain = from[4] == ':';
  const char* at = from + (plain ? 7 : 8);
  if (strchr(at, '/') || strchr(at, '@')) return false;
  if (plain && host && host[0] && !strcasecmp(at, host)) return true;
  char name[64];
  if (!nameOf(at, name, sizeof(name))) return false;
  return privateIp(name) || nearName(name);
}

}  // namespace origin
