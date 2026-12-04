// Claude Code link: the PC forwards Claude Code hook events to the cube (POST /api/claude, see
// tools/claude-hooks), and the cube shows what every session is doing.
//
// The body is the hook's own JSON (https://code.claude.com/docs/en/hooks). Fields used:
//   hook_event_name, session_id, cwd, tool_name, notification_type, message, last_assistant_message
//
//   SessionStart                                  -> idle (session known)
//   UserPromptSubmit, PreToolUse, PostToolUse,
//   PostToolUseFailure, SubagentStop,
//   PermissionDenied (auto mode said no)          -> working (with the tool name)
//   PermissionRequest, Notification permission_prompt
//     / elicitation_dialog / agent_needs_input    -> waiting for the user
//   Notification idle_prompt                      -> reminder that it is still waiting / done
//   Stop                                          -> done        StopFailure -> error
//   SessionEnd                                    -> session removed
//
// Two events come from the voice bridge (tools/voice-bridge), not from Claude Code:
//   CubitchAsk      {session_id, ask_id, summary}  -> waiting, and this prompt may be answered by voice
//   CubitchAskDone  {session_id, ask_id}           -> the prompt is answered (by voice, in the terminal) or gone
//
// No I/O here: handle() and tick() return a Signal and the app decides about sound, screen and memes.
#pragma once
#include <Arduino.h>

class ClaudeLink {
 public:
  enum State : uint8_t { IDLE, DONE, WORKING, ERROR, WAITING };  // ascending priority on the screen
  enum Signal : uint8_t { SIG_NONE, SIG_CHANGED, SIG_WAITING, SIG_DONE, SIG_ERROR, SIG_REMIND };
  struct Session {
    bool used;
    State state;
    char id[12], project[40], tool[24], note[96], ask[24];  // ask: id of a prompt the bridge can answer by voice
    uint32_t since, updated, reminded;
  };
  static constexpr int MAX = 6;
  // A session that ends without its Stop / SessionEnd reaching the cube (a killed terminal, a `claude -p` run
  // whose last hooks are cut off at exit) must not stay "working" on the screen. Silence is the only sign:
  //   thinking (between tools)  4 min without an event   -> idle
  //   inside a tool            20 min                    -> idle (builds and tests can run long)
  //   waiting for the user     30 min                    -> idle (a prompt answered or denied without a hook
//                                                          event, e.g. an auto-denied call, must not hang there)
  //   idle                     30 min                    -> forgotten (it comes back with its next event)
  static constexpr uint32_t REMIND_MS = 30000, REMIND_FOR_MS = 10UL * 60000, THINKING_STALE_MS = 4UL * 60000,
                            TOOL_STALE_MS = 20UL * 60000, WAITING_STALE_MS = 30UL * 60000,
                            DONE_SHOWN_MS = 5UL * 60000, FORGET_MS = 30UL * 60000;

  static const char *stateName(State s) {
    static const char *n[] = {"idle", "done", "working", "error", "waiting"};
    return n[s];
  }

  // 'named' = project name worked out by the hook script (git repository); empty = use the folder of cwd.
  Signal handle(const String &body, uint32_t now, const String &named = "") {
    char event[28] = "", id[12] = "", cwd[200] = "", tool[24] = "", ntype[32] = "", note[96] = "";
    if (!jsonStr(body, "hook_event_name", event, sizeof event)) return SIG_NONE;
    jsonStr(body, "session_id", id, sizeof id);
    if (!id[0]) strcpy(id, "?");
    events++;
    Session *s = find(id);
    if (!strcmp(event, "SessionEnd")) {
      if (s) { s->used = false; version++; }
      return SIG_CHANGED;
    }
    // The project is the last folder of the session's working directory; it can be hidden or renamed.
    const char *base = nullptr;
    if (jsonStr(body, "cwd", cwd, sizeof cwd)) {
      base = cwd;
      for (const char *p = cwd; *p; p++) if ((*p == '/' || *p == '\\') && p[1]) base = p + 1;
    }
    if (named.length()) base = named.c_str();
    if (base) {
      if (listHas(ignore, base)) {
        if (s) { s->used = false; version++; }
        ignored++;
        return SIG_NONE;
      }
    }
    const bool ours = !strncmp(event, "Cubitch", 7), existed = s;
    if (!s && !strcmp(event, "CubitchAskDone")) return SIG_NONE;
    if (!s) s = create(id, now);
    if (base && !(ours && existed)) {  // the bridge names folders more plainly than the hook: keep the hook's name
      String label = aliasOf(base);
      strlcpy(s->project, label.length() ? label.c_str() : base, sizeof s->project);
    }
    State before = s->state;
    s->updated = now;
    Signal sig = SIG_CHANGED;
    if (!strcmp(event, "SessionStart")) {
      set(s, IDLE, now);
    } else if (!strcmp(event, "UserPromptSubmit")) {
      set(s, WORKING, now, true);
      strcpy(s->tool, "thinking");
    } else if (!strcmp(event, "PreToolUse") || !strcmp(event, "PostToolUse") || !strcmp(event, "PostToolUseFailure") || !strcmp(event, "SubagentStop")) {
      set(s, WORKING, now);
      if (jsonStr(body, "tool_name", tool, sizeof tool)) strlcpy(s->tool, tool, sizeof s->tool);
      if (!strcmp(event, "PostToolUse")) strcpy(s->tool, "thinking");
    } else if (!strcmp(event, "PermissionDenied")) {  // the prompt is gone: Claude goes on without the tool
      if (s->state == WAITING) s->note[0] = 0;
      set(s, WORKING, now);
      strcpy(s->tool, "thinking");
    } else if (!strcmp(event, "PermissionRequest")) {
      set(s, WAITING, now);
      if (!s->ask[0] && jsonStr(body, "tool_name", tool, sizeof tool)) snprintf(s->note, sizeof s->note, "allow %s?", tool);
      if (before != WAITING) sig = SIG_WAITING;
    } else if (!strcmp(event, "CubitchAsk")) {
      set(s, WAITING, now);
      jsonStr(body, "ask_id", s->ask, sizeof s->ask);
      if (jsonStr(body, "summary", note, sizeof note)) strlcpy(s->note, note, sizeof s->note);
      if (before != WAITING) sig = SIG_WAITING;
    } else if (!strcmp(event, "CubitchAskDone")) {
      char ask[24] = "";
      jsonStr(body, "ask_id", ask, sizeof ask);
      if (!strcmp(ask, s->ask)) {
        s->ask[0] = 0;
        if (s->state == WAITING) set(s, WORKING, now);  // the tool runs (or not) now; the next hook event tells
        strcpy(s->tool, "thinking");
      }
    } else if (!strcmp(event, "Notification")) {
      jsonStr(body, "notification_type", ntype, sizeof ntype);
      jsonStr(body, "message", note, sizeof note);
      if (!strcmp(ntype, "permission_prompt") || !strcmp(ntype, "elicitation_dialog") || !strcmp(ntype, "agent_needs_input")) {
        set(s, WAITING, now);
        if (note[0] && !s->ask[0]) strlcpy(s->note, note, sizeof s->note);  // the bridge's summary says more
        if (before != WAITING) sig = SIG_WAITING;
      } else if (!strcmp(ntype, "idle_prompt")) {
        if (s->state == WORKING) set(s, DONE, now);
        sig = SIG_REMIND;
      }
    } else if (!strcmp(event, "Stop")) {
      set(s, DONE, now);
      s->note[0] = 0;
      jsonStr(body, "last_assistant_message", s->note, sizeof s->note);
      if (before != DONE) sig = SIG_DONE;
    } else if (!strcmp(event, "StopFailure")) {
      set(s, ERROR, now);
      if (before != ERROR) sig = SIG_ERROR;
    }
    version++;
    return sig;
  }

  // Ageing and reminders; call a few times per second.
  Signal tick(uint32_t now) {
    Signal sig = SIG_NONE;
    for (Session &s : sessions) {
      if (!s.used) continue;
      uint32_t age = now - s.updated, inState = now - s.since;
      bool thinking = !strcmp(s.tool, "thinking");
      if (s.state == WAITING && age > WAITING_STALE_MS) { s.ask[0] = 0; set(&s, IDLE, now); version++; }
      else if (s.state == WAITING && inState < REMIND_FOR_MS && now - s.reminded >= REMIND_MS) { s.reminded = now; sig = SIG_REMIND; }
      else if (s.state == WORKING && age > (thinking ? THINKING_STALE_MS : TOOL_STALE_MS)) { set(&s, IDLE, now); version++; }
      else if ((s.state == DONE || s.state == ERROR) && inState > DONE_SHOWN_MS) { set(&s, IDLE, now); version++; }
      else if (s.state == IDLE && age > FORGET_MS) { s.used = false; version++; }
    }
    return sig;
  }

  static constexpr uint32_t DONE_FRESH_MS = 15000;
  // The session the screen should show: waiting, then error, then one that has just finished, then working,
  // then older finished ones; the most recent wins a tie. nullptr when all are idle.
  const Session *top(uint32_t now) const {
    const Session *best = nullptr;
    int bestRank = 0;
    for (const Session &s : sessions) {
      if (!s.used || s.state == IDLE) continue;
      int rank = s.state == WAITING ? 5 : s.state == ERROR ? 4 : s.state == WORKING ? 2 : (now - s.since < DONE_FRESH_MS ? 3 : 1);
      if (!best || rank > bestRank || (rank == bestRank && s.updated > best->updated)) { best = &s; bestRank = rank; }
    }
    return best;
  }
  int count(State st) const {
    int n = 0;
    for (const Session &s : sessions) if (s.used && s.state == st) n++;
    return n;
  }
  void clear() { memset(sessions, 0, sizeof sessions); version++; }
  // The waiting session whose prompt can be answered by voice (the one on the screen first), or nullptr.
  const Session *askable(uint32_t now) const {
    const Session *t = top(now);
    if (t && t->state == WAITING && t->ask[0]) return t;
    for (const Session &s : sessions) if (s.used && s.state == WAITING && s.ask[0]) return &s;
    return nullptr;
  }
  // The user reacted on the cube (button): stop nagging, keep the state.
  void acknowledge(uint32_t now) {
    for (Session &s : sessions) if (s.used && s.state == WAITING) s.since = now - REMIND_FOR_MS;
  }

  Session sessions[MAX] = {};
  uint32_t version = 0, events = 0, ignored = 0;
  String ignore;  // "name,name": projects that are not shown at all
  String alias;   // "name=label,name=label": other names for projects

  // Case-insensitive lookup of 'name' in a comma separated list.
  static bool listHas(const String &list, const char *name) {
    int from = 0;
    while (from < (int)list.length()) {
      int to = list.indexOf(',', from);
      if (to < 0) to = list.length();
      String item = list.substring(from, to);
      item.trim();
      if (item.length() && item.equalsIgnoreCase(name)) return true;
      from = to + 1;
    }
    return false;
  }
  String aliasOf(const char *name) const {
    int from = 0;
    while (from < (int)alias.length()) {
      int to = alias.indexOf(',', from);
      if (to < 0) to = alias.length();
      int eq = alias.indexOf('=', from);
      if (eq > from && eq < to) {
        String key = alias.substring(from, eq), label = alias.substring(eq + 1, to);
        key.trim();
        label.trim();
        if (key.equalsIgnoreCase(name)) return label;
      }
      from = to + 1;
    }
    return "";
  }

  // First "key":"value" in the JSON text, unescaped into out (also used by Talk.h).
  static bool jsonStr(const String &s, const char *key, char *out, size_t n) {
    String k = String("\"") + key + "\"";
    int i = s.indexOf(k), len = s.length();
    if (i < 0) return false;
    i += k.length();
    while (i < len && (s[i] == ' ' || s[i] == ':')) i++;
    if (i >= len || s[i] != '"') return false;
    i++;
    size_t o = 0;
    auto put = [&](char c) { if (o + 1 < n) out[o++] = c; };
    while (i < len && s[i] != '"') {
      char c = s[i++];
      if (c == '\\' && i < len) {
        char e = s[i++];
        if (e == 'n' || e == 'r' || e == 't') put(' ');
        else if (e == 'u' && i + 4 <= len) {
          uint16_t cp = strtoul(s.substring(i, i + 4).c_str(), nullptr, 16);
          i += 4;
          if (cp < 0x80) put(cp);
          else if (cp < 0x800) { if (o + 2 < n) { put(0xC0 | cp >> 6); put(0x80 | (cp & 0x3F)); } }
          else if (o + 3 < n) { put(0xE0 | cp >> 12); put(0x80 | (cp >> 6 & 0x3F)); put(0x80 | (cp & 0x3F)); }
        } else put(e);
      } else put(c);
    }
    out[o] = 0;
    return true;
  }

 private:
  Session *find(const char *id) {
    for (Session &s : sessions) if (s.used && !strcmp(s.id, id)) return &s;
    return nullptr;
  }
  Session *create(const char *id, uint32_t now) {
    Session *slot = nullptr;
    for (Session &s : sessions) if (!s.used) { slot = &s; break; }
    if (!slot) {  // table full: recycle the least interesting, oldest one
      slot = &sessions[0];
      for (Session &s : sessions) if (s.state < slot->state || (s.state == slot->state && s.updated < slot->updated)) slot = &s;
    }
    memset(slot, 0, sizeof *slot);
    slot->used = true;
    strlcpy(slot->id, id, sizeof slot->id);
    strcpy(slot->project, "?");
    slot->since = slot->updated = now;
    return slot;
  }
  static void set(Session *s, State st, uint32_t now, bool restart = false) {
    if (s->state != st || restart) {
      s->state = st; s->since = now; s->reminded = now;
      if (st != WAITING && st != DONE) s->note[0] = 0;
      if (st != WAITING) s->ask[0] = 0;
    }
  }

};
