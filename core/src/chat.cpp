#include "swbfo/core/chat.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <utility>
#include <format>

namespace swbfo::core {

namespace {

// Control characters out, runs of spaces as one, trimmed, at most `most`
// bytes (not cutting a UTF-8 character in two).
std::string clean(const std::string& text, size_t most) {
    std::string out;
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7F) {
            if (!out.empty() && out.back() != ' ') out += ' ';
            continue;
        }
        if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += ch;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > most) {
        size_t cut = most;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;
        out.resize(cut);
    }
    return out;
}

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
}

bool same_name(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

std::string_view trimmed(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

// The first word of `s`, and what's after it (trimmed).
std::pair<std::string_view, std::string_view> first_word(std::string_view s) {
    s = trimmed(s);
    const size_t space = s.find_first_of(" \t");
    if (space == std::string_view::npos) return {s, {}};
    return {s.substr(0, space), trimmed(s.substr(space + 1))};
}

} // namespace

uint32_t ChatChannel::post(ChatLine line, std::vector<std::string> audience) {
    line.id = next_id_;
    lines_.push_back({std::move(line), std::move(audience)});
    while (lines_.size() > chat_kept) lines_.pop_front();
    return next_id_++;
}

uint32_t ChatChannel::say(const std::string& from, const std::string& text) {
    std::lock_guard lock(mutex_);
    const std::string line = clean(text, chat_max_length);
    if (line.empty() || from.empty()) return 0;
    return post({.from = from, .text = line});
}

uint32_t ChatChannel::local(ChatKind kind, const std::string& from, uint32_t entity, const std::string& text,
                            std::vector<std::string> audience) {
    std::lock_guard lock(mutex_);
    std::string line = clean(text, kind == ChatKind::emote ? chat_max_length + 48 : chat_max_length);
    if (line.empty() || from.empty() || audience.empty()) return 0;
    if (kind == ChatKind::yell) {
        for (char& c : line) {
            if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        }
    }
    return post({.from = from, .text = line, .kind = kind, .entity = entity}, std::move(audience));
}

WhisperResult ChatChannel::whisper(const std::string& from, const std::string& to, const std::string& text) {
    std::lock_guard lock(mutex_);
    const std::string line = clean(text, chat_max_length);
    if (line.empty() || from.empty()) return WhisperResult::empty;
    const std::string them = online_name(to);
    if (them.empty()) return WhisperResult::offline;
    if (them == from) return WhisperResult::self;
    post({.from = them, .text = line, .kind = ChatKind::whisper_out}, {from});
    post({.from = from, .text = line, .kind = ChatKind::whisper_in}, {them});
    replies_[them] = from;
    return WhisperResult::sent;
}

std::string ChatChannel::reply_to(const std::string& name) const {
    std::lock_guard lock(mutex_);
    const auto it = replies_.find(name);
    return it == replies_.end() ? std::string() : it->second;
}

uint32_t ChatChannel::notice(const std::string& to, const std::string& text) {
    std::lock_guard lock(mutex_);
    if (to.empty() || text.empty()) return 0;
    return post({.text = text.substr(0, 255), .kind = ChatKind::notice}, {to});
}

uint32_t ChatChannel::group(const std::string& from, const std::string& text, std::vector<std::string> members) {
    std::lock_guard lock(mutex_);
    const std::string line = clean(text, chat_max_length);
    if (line.empty() || from.empty() || members.empty()) return 0;
    return post({.from = from, .text = line, .kind = ChatKind::group}, std::move(members));
}

uint32_t ChatChannel::announce(const std::string& text) {
    std::lock_guard lock(mutex_);
    if (text.empty()) return 0;
    return post({.text = text.substr(0, 255)});
}

void ChatChannel::arrive(const std::string& name) {
    std::lock_guard lock(mutex_);
    if (name.empty()) return;
    const bool was = online(name);
    ++on_[name];
    leaving_.erase(name);
    if (!was) post({.text = std::format("{} has come online.", name)});
}

void ChatChannel::depart(const std::string& name, double now) {
    std::lock_guard lock(mutex_);
    const auto it = on_.find(name);
    if (it == on_.end()) return;
    if (--it->second <= 0) {
        on_.erase(it);
        leaving_[name] = now;
    }
}

void ChatChannel::update(double now) {
    std::lock_guard lock(mutex_);
    for (auto it = leaving_.begin(); it != leaving_.end();) {
        if (now - it->second >= chat_offline_grace) {
            post({.text = std::format("{} has gone offline.", it->first)});
            replies_.erase(it->first);
            it = leaving_.erase(it);
        } else {
            ++it;
        }
    }
}

std::vector<ChatLine> ChatChannel::since(uint32_t id, size_t most) const {
    std::lock_guard lock(mutex_);
    std::vector<ChatLine> out;
    for (const Kept& kept : lines_) {
        if (kept.line.id > id) out.push_back(kept.line);
    }
    if (out.size() > most) out.erase(out.begin(), out.end() - std::ptrdiff_t(most));
    return out;
}

std::vector<ChatLine> ChatChannel::since_for(const std::string& viewer, uint32_t id, size_t most,
                                             const std::vector<std::string>& ignored) const {
    std::lock_guard lock(mutex_);
    std::vector<ChatLine> out;
    for (const Kept& kept : lines_) {
        if (kept.line.id <= id) continue;
        if (!kept.audience.empty() &&
            std::find(kept.audience.begin(), kept.audience.end(), viewer) == kept.audience.end()) {
            continue;
        }
        // An ignored player's own lines (not the system's, nor a whisper of
        // yours to them, whose `from` is whom it went to).
        if (!kept.line.from.empty() && kept.line.kind != ChatKind::notice &&
            kept.line.kind != ChatKind::whisper_out &&
            std::any_of(ignored.begin(), ignored.end(),
                        [&](const std::string& name) { return same_name(name, kept.line.from); })) {
            continue;
        }
        out.push_back(kept.line);
    }
    if (out.size() > most) out.erase(out.begin(), out.end() - std::ptrdiff_t(most));
    return out;
}

bool ChatChannel::online(const std::string& name) const {
    std::lock_guard lock(mutex_);
    return on_.contains(name) || leaving_.contains(name);
}

std::string ChatChannel::online_name(const std::string& name) const {
    std::lock_guard lock(mutex_);
    if (name.empty()) return {};
    if (online(name)) return name;
    for (const auto& [on, servers] : on_) {
        if (same_name(on, name)) return on;
    }
    for (const auto& [on, when] : leaving_) {
        if (same_name(on, name)) return on;
    }
    return {};
}

ChatCommand parse_chat_command(std::string_view line) {
    line = trimmed(line);
    if (!line.starts_with('/')) return {.text = std::string(line)};
    auto [word, rest] = first_word(line.substr(1));
    std::string command(word);
    for (char& c : command) c = lower(c);
    using K = ChatCommand::Kind;
    const auto is = [&](std::initializer_list<std::string_view> names) {
        return std::find(names.begin(), names.end(), command) != names.end();
    };
    if (is({"say", "s"})) return {K::say, {}, std::string(rest)};
    if (is({"yell", "y", "shout"})) return {K::yell, {}, std::string(rest)};
    if (is({"me", "em", "emote"})) return {K::emote, {}, std::string(rest)};
    if (is({"reply", "r"})) return {K::reply, {}, std::string(rest)};
    if (is({"help", "?"})) return {K::help, {}, std::string(rest)};
    if (is({"emotes", "socials"})) return {K::emotes, {}, std::string(rest)};
    if (is({"startdance", "changedance"})) return {K::dance, {}, std::string(rest)};
    if (is({"startmusic", "changemusic", "song"})) return {K::song, {}, std::string(rest)};
    if (is({"place"})) return {K::place, {}, std::string(rest)};
    if (is({"unplace"})) return {K::unplace, {}, std::string(rest)};
    if (is({"deed"})) return {K::deed, {}, std::string(rest)};
    if (is({"decor"})) return {K::decor, {}, std::string(rest)};
    if (is({"citybattle"})) return {K::battle, {}, std::string(rest)};
    if (is({"unstuck", "stuck"})) return {K::unstuck, {}, {}};
    if (is({"appeals", "appeal"})) return {K::appeals, {}, std::string(rest)};
    if (is({"judge"})) return {K::judge, {}, std::string(rest)};
    if (is({"invite", "inv"})) return {K::invite, std::string(first_word(rest).first), {}};
    if (is({"join", "accept"})) return {K::join, {}, {}};
    if (is({"decline"})) return {K::decline, {}, {}};
    if (is({"leave", "disband", "leavegroup"})) return {K::leave, {}, {}};
    if (is({"kick", "uninvite"})) return {K::kick, std::string(first_word(rest).first), {}};
    if (is({"leader", "promote", "makeleader"})) return {K::leader, std::string(first_word(rest).first), {}};
    if (is({"g", "group", "p", "party"})) return {K::group, {}, std::string(rest)};
    if (is({"friend", "addfriend", "befriend"})) return {K::friend_add, std::string(first_word(rest).first), {}};
    if (is({"unfriend", "removefriend", "delfriend"})) return {K::friend_remove, std::string(first_word(rest).first), {}};
    if (is({"friends", "friendlist", "friendslist"})) return {K::friends, {}, {}};
    if (is({"ignore", "addignore"})) return {K::ignore_add, std::string(first_word(rest).first), {}};
    if (is({"unignore", "removeignore"})) return {K::ignore_remove, std::string(first_word(rest).first), {}};
    if (is({"ignores", "ignorelist", "ignored"})) return {K::ignores, {}, {}};
    if (is({"whisper", "w", "tell", "t"})) {
        const auto [to, text] = first_word(rest);
        return {K::whisper, std::string(to), std::string(text)};
    }
    return {K::social, command, std::string(rest)};
}

} // namespace swbfo::core
