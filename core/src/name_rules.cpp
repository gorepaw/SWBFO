#include "swbfo/core/name_rules.h"

#include <algorithm>
#include <cctype>
#include <span>
#include <vector>

namespace swbfo::core {

namespace {

// The words a name can't hold, kept in ROT13 so this file doesn't read as a
// list of slurs. A term in `any` is caught anywhere in the name; a term in
// `word` only as a whole word of it (or the whole name), because it sits
// inside innocent names too ("Cassian", "Dickens"... and "Torpedo").
// (Generated: lowercase letters only.)
constexpr std::string_view any_rot13[] = {
    "avtt", "snttbg", "sntbg", "phag", "ergneq", "encvfg", "encrl", "zbyrfg", "crqbcuvy", "cnrqbcuvy",
    "cnrqb", "uvgyre", "anmv", "fvrturvy", "urvyuvgyre", "ubybpnhfg", "xxx", "genaal", "furznyr", "juber",
    "fyhg", "pbpxfhpx", "cravf", "intvan", "chffl", "shpx", "ohyyfuvg", "fuvgurnq", "ovgpu", "nffubyr",
    "wvmm", "cbea", "qvyqb", "ahgfnpx", "fpebghz", "grfgvpyr", "betnfz", "vaprfg", "orfgvny", "jrgonpx",
    "ornare", "qnexvr", "enturnq", "gbjryurnq", "cbepuzbaxrl", "whatyrohaal", "xvyylbhefrys", "puvatpubat",
    "tnfpunzore", "wrjxvyy", "xvyywrj", "phzfubg", "oybjwbo", "unaqwbo", "rerpgvba",
};
constexpr std::string_view word_rot13[] = {
    "snt", "sntf", "encr", "encrq", "nff", "nefr", "pbpx", "qvpx", "qvx", "cevpx", "phz", "frzra", "nany",
    "nahf", "gvgf", "gvg", "obbo", "obbof", "frk", "frkl", "ubeal", "pyvg", "puvax", "tbbx", "fcvp", "fcvpx",
    "xvxr", "pbba", "cnxv", "qlxr", "ubzb", "yrfob", "wnc", "fnzob", "xlf", "spx", "sphx", "avt", "avtf",
    "arteb", "artebvq", "fuvg", "fuvgf", "fuvggl", "cvff", "shx", "shxf", "crqb", "crqbf", "jnax", "gjng",
    "zvys", "obare", "ubbxre",
};

// Names the game's staff would use (Game Masters are marked in game, not by name).
constexpr std::string_view staff_any[] = {"admin", "moderator", "gamemaster", "swbfo", "developer"};
constexpr std::string_view staff_word[] = {"mod", "mods", "gm", "dev", "devs", "staff", "support", "official",
                                           "system", "server", "owner"};

std::string rot13(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = char('a' + (c - 'a' + 13) % 26);
    }
    return out;
}

std::vector<std::string> decoded(std::span<const std::string_view> list) {
    std::vector<std::string> out;
    for (std::string_view s : list) out.push_back(rot13(s));
    return out;
}

bool is_vowel(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y'; }

// Lowercase, digits read as the letters they stand in for (`one` for 1: i or l).
std::string plain(std::string_view s, char one) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '0': out += 'o'; break;
            case '1': out += one; break;
            case '3': out += 'e'; break;
            case '4': out += 'a'; break;
            case '5': out += 's'; break;
            case '7': out += 't'; break;
            case '8': out += 'b'; break;
            case '9': out += 'g'; break;
            default:
                if (std::isalpha(static_cast<unsigned char>(c))) out += char(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return out;
}

// Stretched words squeezed back: a vowel run to one, a consonant run to two
// ("fuuuck" -> "fuck", "fuckkkk" -> "fuckk"), so doubled consonants still count.
std::string squeezed(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        size_t run = 0;
        while (run < out.size() && out[out.size() - 1 - run] == s[i]) ++run;
        if (run >= (is_vowel(s[i]) ? 1u : 2u)) continue;
        out += s[i];
    }
    return out;
}

std::vector<std::string> words_of(std::string_view name) {
    std::vector<std::string> out(1);
    for (char c : name) {
        if (c == ' ' || c == '-' || c == '\'') {
            if (!out.back().empty()) out.emplace_back();
        } else {
            out.back() += c;
        }
    }
    if (out.back().empty()) out.pop_back();
    return out;
}

} // namespace

std::string character_name_problem(std::string_view name) {
    if (name.size() < character_name_min || name.size() > character_name_max) {
        return "Names are 2 to 20 characters long.";
    }
    int digits = 0;
    for (char c : name) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isdigit(u)) {
            ++digits;
        } else if (!std::isalpha(u) && c != ' ' && c != '-' && c != '\'') {
            return "Names use letters, spaces, hyphens and apostrophes (and up to 2 digits).";
        }
    }
    if (digits > 2) return "Names can hold up to 2 digits.";
    if (!std::isalpha(static_cast<unsigned char>(name.front()))) return "Names start with a letter.";
    const char last = name.back();
    if (last == ' ' || last == '-' || last == '\'') return "Names end with a letter or digit.";
    for (size_t i = 1; i < name.size(); ++i) {
        const bool mark = name[i] == ' ' || name[i] == '-' || name[i] == '\'';
        const bool before = name[i - 1] == ' ' || name[i - 1] == '-' || name[i - 1] == '\'';
        if (mark && before) return "Spaces, hyphens and apostrophes go between letters, one at a time.";
    }
    if (std::count(name.begin(), name.end(), ' ') > 2) return "Names have at most 3 words.";
    for (size_t i = 2; i < name.size(); ++i) {
        const auto a = std::tolower(static_cast<unsigned char>(name[i - 2]));
        if (std::isalpha(a) && a == std::tolower(static_cast<unsigned char>(name[i - 1])) &&
            a == std::tolower(static_cast<unsigned char>(name[i]))) {
            return "Names can't repeat a letter 3 times in a row.";
        }
    }

    static const std::vector<std::string> any = decoded(any_rot13);
    static const std::vector<std::string> word = decoded(word_rot13);
    const std::string offensive = "That name isn't allowed: names can't be offensive.";
    const std::string staff = "That name could pass for staff: pick another.";
    const auto plain_also_squeezed = [](const std::string& p, std::string_view term, bool whole) {
        // As typed, then squeezed (only for terms squeezing leaves alone).
        const std::string sq = squeezed(p);
        const bool squeezable = squeezed(std::string(term)) == term;
        if (whole) return p == term || (squeezable && sq == term);
        return p.find(term) != std::string::npos || (squeezable && sq.find(term) != std::string::npos);
    };
    for (const char one : {'i', 'l'}) {
        const std::string joined = plain(name, one);
        std::vector<std::string> words;
        for (const std::string& w : words_of(name)) words.push_back(plain(w, one));
        for (const std::string& t : any) {
            if (plain_also_squeezed(joined, t, false)) return offensive;
        }
        for (const std::string& t : word) {
            if (plain_also_squeezed(joined, t, true)) return offensive;
            for (const std::string& w : words) {
                if (plain_also_squeezed(w, t, true)) return offensive;
            }
        }
        for (std::string_view t : staff_any) {
            if (plain_also_squeezed(joined, t, false)) return staff;
        }
        for (std::string_view t : staff_word) {
            if (plain_also_squeezed(joined, t, true)) return staff;
            for (const std::string& w : words) {
                if (plain_also_squeezed(w, t, true)) return staff;
            }
        }
    }
    return {};
}

bool offensive_text(std::string_view text) {
    static const std::vector<std::string> any = decoded(any_rot13);
    static const std::vector<std::string> word = decoded(word_rot13);
    const auto hit = [](const std::string& p, std::string_view term, bool whole) {
        const std::string sq = squeezed(p);
        const bool squeezable = squeezed(std::string(term)) == term;
        if (whole) return p == term || (squeezable && sq == term);
        return p.find(term) != std::string::npos || (squeezable && sq.find(term) != std::string::npos);
    };
    // Word by word (split at spaces; a word's hyphens, apostrophes and other
    // marks dropped, so "f-u-c-k" is one word), and the single letters spaced
    // out in a row joined ("f u c k").
    std::vector<std::string> tokens(1);
    std::string spaced;
    const auto end_token = [&]() {
        if (tokens.back().empty()) return;
        if (tokens.back().size() == 1) {
            spaced += tokens.back();
        } else if (!spaced.empty()) {
            tokens.insert(tokens.end() - 1, spaced);
            spaced.clear();
        }
        tokens.emplace_back();
    };
    for (const char c : text) {
        if (c == ' ' || c == '\n' || c == '\t') {
            end_token();
        } else {
            tokens.back() += c;
        }
    }
    end_token();
    if (!spaced.empty()) tokens.push_back(spaced);
    for (const char one : {'i', 'l'}) {
        for (const std::string& token : tokens) {
            const std::string p = plain(token, one);
            if (p.empty()) continue;
            for (const std::string& t : any) {
                if (hit(p, t, false)) return true;
            }
            for (const std::string& t : word) {
                if (hit(p, t, true)) return true;
            }
        }
    }
    return false;
}

} // namespace swbfo::core
