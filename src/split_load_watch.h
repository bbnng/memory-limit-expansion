// When has a "map", "load", "changelevel", "reload" or "restart" command failed? (split_server.cpp; no
// engine or Windows calls here, so offline unit tests can drive it.)
//
// The engine never starts a level inside the command. The text waits in the command buffer until a host
// frame passes Host_FilterTime (RunFrame returns without one while fps_max holds it back); the command then
// only writes the next state of CHostState (engine.dll 0x20D5E0B0: +0 current state, +4 next state); at the
// end of that frame the state machine goes to "shut the game down", and the level itself is loaded at the
// start of a later RunFrame. So a number of RunFrame calls without a new level says nothing. The command
// is over only when the command buffer is empty and both host states are back at "run", and it has failed
// only if no level runs that was not there before.
#pragma once

namespace memx {

struct LoadWatch {
    static constexpr int kHostRun = 4;                 // CHostState: HS_RUN, nothing left to do
    // The engine must stay at rest this long without a new level: a plugin that hooks the level commands
    // (to fade the sound or the picture out first) may hold one back for a moment and queue it again.
    static constexpr unsigned long kRestMs = 1000;

    bool pending = false;
    long id = 0;               // the game's number for the command ("memx:loadid"; 0: sent without one)
    int spawn_before = 0;      // svs.spawncount when the command was queued
    bool resting = false;
    unsigned long rest_since = 0;

    void begin(long command_id, int spawncount) {
        pending = true;
        id = command_id;
        spawn_before = spawncount;
        resting = false;
    }

    // After each RunFrame. True once for a command that ended without a level.
    bool failed(bool cbuf_empty, int host_state, int host_next_state, bool sv_active, int spawncount, unsigned long now_ms) {
        if (!pending) return false;
        if (!cbuf_empty || host_state != kHostRun || host_next_state != kHostRun) {
            resting = false;   // the command, or the level load it asked for, is still to come
            return false;
        }
        if (sv_active && spawncount != spawn_before) {
            pending = false;   // the level is up ("memx:ready")
            return false;
        }
        if (!resting) {
            resting = true;
            rest_since = now_ms;
            return false;
        }
        if (now_ms - rest_since < kRestMs) return false;
        pending = false;
        return true;
    }
};

// a console line that asks the engine for a level
inline bool is_level_command(const char *line) {
    static const char *const kVerbs[] = {"map", "load", "changelevel", "changelevel2", "reload", "restart"};
    while (*line == ' ' || *line == '\t') ++line;
    for (const char *verb : kVerbs) {
        const char *a = line, *b = verb;
        while (*b && (*a | 0x20) == *b) { ++a; ++b; }
        if (!*b && (*a == 0 || *a == ' ' || *a == '\t')) return true;
    }
    return false;
}

// Extracts the short map name ("maps/la_hub_1.bsp" -> "la_hub_1") that GameUI.dll looks up in
// vdata/system/mapnames.txt when preloading the location name for a manual save.
inline bool extract_map_short_name(const char *level, char *out, unsigned int cap) {
    if (!out || cap == 0) return false;
    out[0] = '\0';
    if (!level || !*level) return false;
    const char *p = level;
    // Strip optional leading "maps/" or "maps\" (case-insensitive)
    if ((p[0] == 'm' || p[0] == 'M') && (p[1] == 'a' || p[1] == 'A') &&
        (p[2] == 'p' || p[2] == 'P') && (p[3] == 's' || p[3] == 'S') &&
        (p[4] == '/' || p[4] == '\\')) {
        p += 5;
    }
    unsigned int len = 0;
    while (p[len] != '\0') ++len;
    // Strip optional trailing ".bsp" (case-insensitive)
    if (len >= 4 && p[len - 4] == '.' &&
        (p[len - 3] == 'b' || p[len - 3] == 'B') &&
        (p[len - 2] == 's' || p[len - 2] == 'S') &&
        (p[len - 1] == 'p' || p[len - 1] == 'P')) {
        len -= 4;
    }
    if (len == 0) return false;
    if (len >= cap) len = cap - 1;
    for (unsigned int i = 0; i < len; ++i) out[i] = p[i];
    out[len] = '\0';
    return true;
}

// Parses a standalone "-memx_out <decimal handle>" argument from the server command line.
inline bool parse_memx_out_handle(const char *cmdline, unsigned long *out_val) {
    if (!cmdline || !out_val) return false;
    const char *p = cmdline;
    while (*p) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p) break;
        const char *tok = p;
        bool in_quotes = false;
        while (*p && (in_quotes || (*p != ' ' && *p != '\t'))) {
            if (*p == '"') in_quotes = !in_quotes;
            ++p;
        }
        if ((p - tok) == 9 &&
            tok[0] == '-' && tok[1] == 'm' && tok[2] == 'e' && tok[3] == 'm' &&
            tok[4] == 'x' && tok[5] == '_' && tok[6] == 'o' && tok[7] == 'u' && tok[8] == 't') {
            while (*p == ' ' || *p == '\t') ++p;
            if (*p < '0' || *p > '9') return false;
            unsigned long v = 0;
            while (*p >= '0' && *p <= '9') {
                unsigned long d = (unsigned long)(*p - '0');
                if (v > (0xFFFFFFFFul - d) / 10ul) return false;
                v = v * 10ul + d;
                ++p;
            }
            if ((*p != '\0' && *p != ' ' && *p != '\t') || v == 0) return false;
            *out_val = v;
            return true;
        }
    }
    return false;
}

} // namespace memx
