#include <RotctlProtocol.h>

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace RotctlProtocol {

    // Commands, single characters as in rotctld, long names map onto them
    enum Command : int {
        CMD_NONE = 0,
        CMD_SET_POS = 'P',
        CMD_GET_POS = 'p',
        CMD_PARK = 'K',
        CMD_STOP = 'S',
        CMD_RESET = 'R',
        CMD_MOVE = 'M',
        CMD_GET_INFO = '_',
        CMD_GET_STATUS = 's',
        CMD_QUIT = 'q',
        CMD_DUMP_STATE = 0x8f,      // No short form, like in rotctld
        CMD_UNSUPPORTED = 0x100     // Known to rotctld, not supported here
    };

    struct CommandInfo {
        int cmd;
        const char *name;
        int n_args;
        bool has_output;            // Returns values instead of only "RPRT 0"
        const char *out1;           // Labels of output values (extended response)
        const char *out2;
    };

    const CommandInfo commands[] = {
        { CMD_SET_POS,    "set_pos",    2, false, nullptr,        nullptr },
        { CMD_GET_POS,    "get_pos",    0, true,  "Azimuth",      "Elevation" },
        { CMD_PARK,       "park",       0, false, nullptr,        nullptr },
        { CMD_STOP,       "stop",       0, false, nullptr,        nullptr },
        { CMD_RESET,      "reset",      1, false, nullptr,        nullptr },
        { CMD_MOVE,       "move",       2, false, nullptr,        nullptr },
        { CMD_GET_INFO,   "get_info",   0, true,  "Info",         nullptr },
        { CMD_GET_STATUS, "get_status", 0, true,  "Status flags", nullptr },
        { CMD_DUMP_STATE, "dump_state", 0, true,  nullptr,        nullptr },
        { CMD_QUIT,       "quit",       0, false, nullptr,        nullptr },
    };

    // Commands of rotctld that are recognised but not supported
    const char unsupported_short[] = "VvUuXxCw13LlDdEeBAa";

    // => Find a command by its short form or long name
    const CommandInfo *findCommand(int cmd) {
        for (const CommandInfo &info : commands) {
            if (info.cmd == cmd) {
                return &info;
            }
        }
        return nullptr;
    }

    int commandByName(const std::string &name) {
        for (const CommandInfo &info : commands) {
            if (name == info.name) {
                return info.cmd;
            }
        }
        return CMD_UNSUPPORTED;
    }

    // => Split a line into words
    std::vector<std::string> splitWords(const std::string &line) {
        std::vector<std::string> words;
        std::string word;
        for (char c : line) {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (!word.empty()) {
                    words.push_back(word);
                    word.clear();
                }
            } else {
                word += c;
            }
        }
        if (!word.empty()) {
            words.push_back(word);
        }
        return words;
    }

    // => Parse a float, the whole word must be a number
    bool parseFloat(const std::string &s, float &value) {
        if (s.empty()) {
            return false;
        }
        char *end;
        value = strtof(s.c_str(), &end);
        return *end == '\0' && value == value;  // Not NaN
    }

    // => Parse an int, the whole word must be a number
    bool parseInt(const std::string &s, int &value) {
        if (s.empty()) {
            return false;
        }
        char *end;
        long v = strtol(s.c_str(), &end, 10);
        value = (int) v;
        return *end == '\0';
    }

    // => Parse a move direction, by number or name as rotctl does
    bool parseDirection(const std::string &s, int &dir) {
        struct { const char *name; int dir; } names[] = {
            { "LEFT", ROT_MOVE_LEFT }, { "CCW", ROT_MOVE_LEFT },
            { "RIGHT", ROT_MOVE_RIGHT }, { "CW", ROT_MOVE_RIGHT },
            { "UP", ROT_MOVE_UP }, { "DOWN", ROT_MOVE_DOWN },
            { "UP_LEFT", ROT_MOVE_UP_LEFT }, { "UP_CCW", ROT_MOVE_UP_LEFT },
            { "UP_RIGHT", ROT_MOVE_UP_RIGHT }, { "UP_CW", ROT_MOVE_UP_RIGHT },
            { "DOWN_LEFT", ROT_MOVE_DOWN_LEFT }, { "DOWN_CCW", ROT_MOVE_DOWN_LEFT },
            { "DOWN_RIGHT", ROT_MOVE_DOWN_RIGHT }, { "DOWN_CW", ROT_MOVE_DOWN_RIGHT },
        };
        for (const auto &n : names) {
            if (s == n.name) {
                dir = n.dir;
                return true;
            }
        }
        return parseInt(s, dir);
    }

    // => Append printf-formatted text
    void appendf(std::string &out, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
    void appendf(std::string &out, const char *fmt, ...) {
        char buf[96];
        va_list args;
        va_start(args, fmt);
        int n = vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        if (n > 0) {
            out.append(buf, (size_t) n < sizeof(buf) ? (size_t) n : sizeof(buf) - 1);
        }
    }

    // => Status flags as text, like rot_sprintf_status()
    std::string statusText(unsigned status) {
        struct { unsigned flag; const char *name; } names[] = {
            { ROT_STATUS_BUSY, "BUSY" },
            { ROT_STATUS_MOVING, "MOVING" },
            { ROT_STATUS_MOVING_AZ, "MOVING_AZ" },
            { ROT_STATUS_MOVING_LEFT, "MOVING_LEFT" },
            { ROT_STATUS_MOVING_RIGHT, "MOVING_RIGHT" },
        };
        std::string s;
        for (const auto &n : names) {
            if (status & n.flag) {
                s += n.name;
                s += ' ';
            }
        }
        return s;
    }

    // => Execute a command, append its output values (not the RPRT line).
    // Returns RIG_OK or an error code.
    int execute(const CommandInfo &info, const std::vector<std::string> &args,
                Backend &backend, bool ext, char sep, std::string &out) {
        switch (info.cmd) {
            case CMD_SET_POS: {
                float az, el;
                if (!parseFloat(args[0], az) || !parseFloat(args[1], el)) {
                    return RIG_EINVAL;
                }
                return backend.setPosition(az, el);
            }

            case CMD_GET_POS: {
                const float az = backend.getAzimuth();
                if (ext) { out += info.out1; out += ": "; }
                appendf(out, "%.2f%c", az, sep);
                if (ext) { out += info.out2; out += ": "; }
                appendf(out, "%.2f%c", 0.0, sep);
                return RIG_OK;
            }

            case CMD_PARK:
                return backend.park();

            case CMD_STOP:
                return backend.stop();

            case CMD_RESET: {
                int reset;
                if (!parseInt(args[0], reset)) {
                    return RIG_EINVAL;
                }
                return backend.reset(reset);
            }

            case CMD_MOVE: {
                int dir, speed;
                if (!parseDirection(args[0], dir) || !parseInt(args[1], speed)) {
                    return RIG_EINVAL;
                }
                return backend.move(dir, speed);
            }

            case CMD_GET_INFO:
                if (ext) { out += info.out1; out += ": "; }
                out += backend.getInfo();
                out += sep;
                return RIG_OK;

            case CMD_GET_STATUS:
                if (ext) { out += info.out1; out += ": "; }
                out += statusText(backend.getStatus());
                out += sep;
                return RIG_OK;

            case CMD_DUMP_STATE:
                if (ext) { out += "rotctld Protocol Ver: "; }
                appendf(out, "%d%c", ROTCTLD_PROT_VER, sep);
                if (ext) { out += "Rotor Model: "; }
                appendf(out, "%d%c", backend.model(), sep);
                appendf(out, "%s%f%c", ext ? "Minimum Azimuth: " : "min_az=", backend.minAz(), sep);
                appendf(out, "%s%f%c", ext ? "Maximum Azimuth: " : "max_az=", backend.maxAz(), sep);
                // Elevation is accepted and ignored, so clients may send any elevation
                appendf(out, "%s%f%c", ext ? "Minimum Elevation: " : "min_el=", 0.0, sep);
                appendf(out, "%s%f%c", ext ? "Maximum Elevation: " : "max_el=", 90.0, sep);
                appendf(out, "%s%d%c", ext ? "South Zero: " : "south_zero=", 0, sep);
                appendf(out, "rot_type=Az%c", sep);
                appendf(out, "done%c", sep);
                return RIG_OK;
        }
        return RIG_ENIMPL;
    }

    // => Process one received line
    bool processLine(const std::string &line, Backend &backend, std::string &out) {
        std::vector<std::string> words = splitWords(line);

        for (size_t i = 0; i < words.size(); ++i) {
            std::string word = words[i];
            bool ext = false;
            char sep = '\n';

            // Extended response: leading '+', or a punctuation character used as separator
            if (word[0] == '+') {
                ext = true;
                word.erase(0, 1);
            } else if (ispunct((unsigned char) word[0]) && word[0] != '\\' &&
                       word[0] != '_' && word[0] != '#' && word.size() > 1) {
                ext = true;
                sep = word[0];
                word.erase(0, 1);
            }
            if (word.empty()) {
                continue;
            }

            // Comment, ignore the rest of the line
            if (word[0] == '#') {
                break;
            }

            int cmd;
            if (word[0] == '\\') {
                cmd = commandByName(word.substr(1));
            } else {
                cmd = (unsigned char) word[0];
                if (cmd == 'Q') {
                    cmd = CMD_QUIT;
                } else if (strchr(unsupported_short, cmd) != nullptr) {
                    cmd = CMD_UNSUPPORTED;
                }
                // rotctld reads commands character by character:
                // the rest of the word is the next word
                if (word.size() > 1) {
                    words.insert(words.begin() + i + 1, word.substr(1));
                }
            }

            if (cmd == CMD_QUIT) {
                return false;
            }

            const CommandInfo *info = findCommand(cmd);
            if (info == nullptr) {
                // Unknown or unsupported command. rotctld itself sends nothing
                // in this case, which leaves clients waiting, so report an error.
                // Its arguments are unknown, so skip the rest of the line.
                appendf(out, "RPRT %d\n", -RIG_ENIMPL);
                break;
            }

            // Collect arguments, they must be on the same line
            std::vector<std::string> args;
            for (int a = 0; a < info->n_args && i + 1 < words.size(); ++a) {
                args.push_back(words[++i]);
            }

            if (ext) {
                out += info->name;
                out += ':';
                for (const std::string &arg : args) {
                    out += ' ';
                    out += arg;
                }
                out += sep;
            }

            int ret = RIG_EINVAL;
            if ((int) args.size() == info->n_args) {
                ret = execute(*info, args, backend, ext, sep, out);
            }

            // Getters answer with their values only, everything else with "RPRT <code>".
            // Errors and the extended response always end with "RPRT <code>".
            if (ret != RIG_OK || ext || !info->has_output) {
                appendf(out, "RPRT %d\n", ret == RIG_OK ? 0 : -ret);
            }
        }
        return true;
    }
}
