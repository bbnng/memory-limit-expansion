// Console text the server process runs before it knows the game process's command names (split_server.cpp; no
// engine or Windows calls here, so offline unit tests can drive it).
//
// Host_Init (engine.dll 0x2008F00D) runs "exec valve.rc", and valve.rc runs autoexec.cfg, in the server process
// too. A line there that sets one of client.dll's variables (r_watercullenable "1") or runs one of its commands
// names nothing the server has, so Cmd_ExecuteString hands it to the console's Python (0x2002EC13 -> 0x200DAB20),
// which prints "Syntax Error: invalid syntax". The game process runs the same cfg files itself, where those names
// exist. Such text is held until the game's names arrive ("memx:gamecmds"); then a line that names one of the
// game's commands or variables is left to the game, and every other line goes to Python as before.
#pragma once
#include <cctype>
#include <cstddef>
#include <string>
#include <vector>

namespace memx {

// The first word of a console line in lower case, as the game's command names are kept (at most 64 characters).
inline std::string console_first_word(const char *text) {
    std::string first;
    if (!text) return first;
    const char *p = text;
    while (*p == ' ' || *p == '\t') ++p;
    for (; *p && *p != ' ' && *p != '\t' && *p != '"' && *p != ';' && *p != '\r' && *p != '\n' && first.size() < 64; ++p)
        first += (char)tolower((unsigned char)*p);
    return first;
}

struct StartupText {
    static constexpr size_t kMaxHeld = 256;    // lines kept; more are counted and left out
    static constexpr size_t kMaxLength = 980;  // characters of a line kept (under Cbuf_Execute's 1024-byte buffer)

    bool open = true;                // the game's command names have not come yet
    std::vector<std::string> held;   // in the order they came
    size_t left_out = 0;             // lines past kMaxHeld

    // True: the text is kept for later and must not run now.
    bool hold(const char *text) {
        if (!open) return false;
        if (!text) return true;
        if (held.size() >= kMaxHeld) {
            ++left_out;
            return true;
        }
        std::string line;
        for (const char *p = text; *p && *p != '\r' && *p != '\n' && line.size() < kMaxLength; ++p) line += *p;
        held.push_back(std::move(line));
        return true;
    }

    // Once the game's names are known: each held line, in order, either names one of them (game_line) or goes to
    // Python (python_line). From then on nothing is held.
    template <class IsGameName, class GameLine, class PythonLine>
    void release(IsGameName is_game_name, GameLine game_line, PythonLine python_line) {
        if (!open) return;
        open = false;
        std::vector<std::string> lines;
        lines.swap(held);
        for (const std::string &line : lines) {
            if (line.empty()) continue;
            std::string first = console_first_word(line.c_str());
            if (!first.empty() && is_game_name(first)) game_line(line);
            else python_line(line);
        }
    }
};

} // namespace memx
