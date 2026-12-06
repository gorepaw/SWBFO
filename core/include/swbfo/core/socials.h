#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace swbfo::core {

// Galaxies' socials (the emotes: /bow, /wave, /cheer...), exported from its
// string/en/socials.stf by `swgtool export-socials` into
// game/imported_assets/chat/socials.tsv. Each has its lines for three
// cases: done alone, to oneself, and to someone; each as the one doing it
// reads it ("You bow."), as those near do ("%TU bows."), and done to
// someone, as they do ("%TU bows to you."). In them %TU is who does it, %TT
// whom at; %SU %OU %PU and %ST %OT %PT their pronouns (he, him, his).
struct Social {
    std::string name;  // what's typed after the slash (lowercase)
    // Galaxies' animations (all_b_emt_<name>): alone, to oneself, to someone.
    std::array<std::string, 3> animations;
    std::string alone_you, alone_others;
    std::string self_you, self_others;
    std::string target_you, target_others, target_them;
};

// Who's in a social's line: a name and pronouns.
struct SocialPerson {
    enum class Pronouns : uint8_t { he, she, they, it };
    std::string name;
    Pronouns pronouns = Pronouns::they;
};

// What a social comes to: the lines for the one doing it, its target (if
// someone else), and everyone else near. Empty `you`: it can't be done so
// (needs a target, or can't have one).
struct SocialLines {
    std::string you, them, others;
};

class Socials {
public:
    // Reads the export (missing or unreadable: none).
    static Socials load(const std::filesystem::path& path);
    // From the export's text (name, animations x3, then the seven lines;
    // tab-separated, a line per social, "#" lines skipped).
    static Socials parse(const std::string& text);

    const Social* find(const std::string& name) const;
    // Their names, in order.
    std::vector<std::string> names() const;
    size_t size() const { return socials_.size(); }
    bool empty() const { return socials_.empty(); }

private:
    std::map<std::string, Social> socials_;
};

// `social`'s lines, `actor` doing it alone (no target), to themself
// (target == actor's name), or to `target`.
SocialLines social_lines(const Social& social, const SocialPerson& actor, const SocialPerson* target);

// One table for every server reading the same file (the process's planets).
std::shared_ptr<const Socials> shared_socials(const std::filesystem::path& path);

} // namespace swbfo::core
