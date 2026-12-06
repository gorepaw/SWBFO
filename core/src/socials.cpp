#include "swbfo/core/socials.h"

#include <fstream>
#include <string>
#include <vector>
#include <mutex>
#include <sstream>

namespace swbfo::core {

namespace {

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        const size_t tab = line.find('\t', start);
        out.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
        if (tab == std::string::npos) break;
        start = tab + 1;
    }
    if (!out.empty() && !out.back().empty() && out.back().back() == '\r') out.back().pop_back();
    return out;
}

struct Words {
    const char* subject;
    const char* object;
    const char* possessive;
};

Words words(SocialPerson::Pronouns p) {
    switch (p) {
    case SocialPerson::Pronouns::he: return {"he", "him", "his"};
    case SocialPerson::Pronouns::she: return {"she", "her", "her"};
    case SocialPerson::Pronouns::it: return {"it", "it", "its"};
    case SocialPerson::Pronouns::they: break;
    }
    return {"they", "them", "their"};
}

// A line's tokens filled in, its first letter a capital.
std::string fill(const std::string& form, const SocialPerson& actor, const SocialPerson& target) {
    std::string out;
    out.reserve(form.size() + 16);
    for (size_t i = 0; i < form.size(); ++i) {
        if (form[i] != '%' || i + 2 >= form.size()) {
            out += form[i];
            continue;
        }
        const char what = form[i + 1];
        const char who = form[i + 2];
        const SocialPerson* person = who == 'U' ? &actor : (who == 'T' ? &target : nullptr);
        if (person == nullptr) {
            out += form[i];
            continue;
        }
        const Words w = words(person->pronouns);
        switch (what) {
        case 'T': out += person->name; break;
        case 'S': out += w.subject; break;
        case 'O': out += w.object; break;
        case 'P': out += w.possessive; break;
        default: out += form[i]; continue;
        }
        i += 2;
    }
    if (!out.empty() && out[0] >= 'a' && out[0] <= 'z') out[0] = char(out[0] - 'a' + 'A');
    return out;
}

} // namespace

Socials Socials::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream text;
    text << in.rdbuf();
    return parse(text.str());
}

Socials Socials::parse(const std::string& text) {
    Socials out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> f = split_tabs(line);
        if (f.size() < 11 || f[0].empty()) continue;
        Social s;
        s.name = f[0];
        for (char& c : s.name) {
            if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        }
        s.animations = {f[1], f[2], f[3]};
        s.alone_you = f[4];
        s.alone_others = f[5];
        s.self_you = f[6];
        s.self_others = f[7];
        s.target_you = f[8];
        s.target_others = f[9];
        s.target_them = f[10];
        out.socials_[s.name] = std::move(s);
    }
    return out;
}

const Social* Socials::find(const std::string& name) const {
    const auto it = socials_.find(name);
    return it == socials_.end() ? nullptr : &it->second;
}

std::vector<std::string> Socials::names() const {
    std::vector<std::string> out;
    out.reserve(socials_.size());
    for (const auto& [name, social] : socials_) out.push_back(name);
    return out;
}

SocialLines social_lines(const Social& social, const SocialPerson& actor, const SocialPerson* target) {
    // A line missing for the one doing it: what those near read.
    const auto pick = [](const std::string& mine, const std::string& theirs) { return mine.empty() ? theirs : mine; };
    SocialLines out;
    const SocialPerson nobody;
    if (target != nullptr && target->name != actor.name) {
        if (social.target_others.empty()) return out;
        out.you = fill(pick(social.target_you, social.target_others), actor, *target);
        out.others = fill(social.target_others, actor, *target);
        out.them = social.target_them.empty() ? out.others : fill(social.target_them, actor, *target);
        return out;
    }
    if (target != nullptr && !social.self_others.empty()) {
        out.you = fill(pick(social.self_you, social.self_others), actor, actor);
        out.others = fill(social.self_others, actor, actor);
        return out;
    }
    if (social.alone_others.empty()) return out;
    out.you = fill(pick(social.alone_you, social.alone_others), actor, nobody);
    out.others = fill(social.alone_others, actor, nobody);
    return out;
}

std::shared_ptr<const Socials> shared_socials(const std::filesystem::path& path) {
    static std::mutex mutex;
    static std::map<std::string, std::weak_ptr<const Socials>> cache;
    const std::lock_guard lock(mutex);
    std::error_code ec;
    const std::string key = std::filesystem::weakly_canonical(path, ec).string();
    if (auto kept = cache[key].lock()) return kept;
    auto loaded = std::make_shared<const Socials>(Socials::load(path));
    cache[key] = loaded;
    return loaded;
}

} // namespace swbfo::core
