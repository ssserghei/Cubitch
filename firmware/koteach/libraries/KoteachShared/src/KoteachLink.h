// MAIN <-> DOP link: UART between the two ESP32-S3 of Cat Body v2.1.
//
//   MAIN GPIO11 (TX) --R48 100R--> DOP GPIO11 (RX)
//   MAIN GPIO12 (RX) <--R46 100R-- DOP GPIO10 (TX)
//
// Text lines, '\n' terminated, fields separated by TAB, UTF-8 text. Text fields never contain TAB or newline
// (clean() replaces them). MAIN owns the Claude state; DOP only draws what it is told.
//
// MAIN -> DOP
//   C <version>                                     start of a Claude snapshot
//   S <state> <age s> <project> <tool> <note>       one session (state: ClaudeLink::State as a number)
//   E                                               end of the snapshot: DOP shows it
//   M <title> <line>                                a message screen (setup, Wi-Fi); empty title = none
//   I <line>                                        status line of the idle screen (address, Wi-Fi state)
//   B <percent>                                     backlight
//   V <percent>                                     volume changed (shown for a moment)
//   P <soc %> <charge> <usb> <mV>                   battery: soc -1 = no gauge; charge 0 not charging,
//                                                   1 pre-charge, 2 charging, 3 full; usb 1 = USB power in
//   D <title> <ip> <wifi%> <ram%> <bat%> <line1>..<line6>
//                                                   device status screen (uptime and the rest), as on the cube;
//                                                   'D' alone closes it. DOP closes it itself after 15 s
// DOP -> MAIN
//   R                                               DOP has (re)started: send everything again
//
// The snapshot is resent every 2 s even without changes, so a lost line heals itself.
#pragma once
#include <Arduino.h>

namespace KLink {

constexpr uint32_t BAUD = 460800;
constexpr size_t MAX_LINE = 400;

// Copies s into out with TAB / CR / LF replaced by spaces.
inline String clean(const char *s) {
  String o;
  for (; *s; s++) o += (*s == '\t' || *s == '\r' || *s == '\n') ? ' ' : *s;
  return o;
}

// Collects bytes into lines; feed() returns true when 'line' holds a complete one.
class LineReader {
 public:
  bool feed(char c) {
    if (c == '\r') return false;
    if (c == '\n') {
      line = String(buf, len);
      len = 0;
      return true;
    }
    if (len < MAX_LINE) buf[len++] = c;
    return false;
  }
  String line;

 private:
  char buf[MAX_LINE];
  size_t len = 0;
};

// Splits a line at TABs; returns the number of fields (at most n).
inline int split(const String &line, String *out, int n) {
  int k = 0, from = 0;
  while (k < n) {
    int to = line.indexOf('\t', from);
    if (to < 0) { out[k++] = line.substring(from); break; }
    out[k++] = line.substring(from, to);
    from = to + 1;
  }
  return k;
}

}  // namespace KLink
