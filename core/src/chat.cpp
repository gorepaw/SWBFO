#include "swbfo/core/chat.h"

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

} // namespace

uint32_t ChatChannel::post(const std::string& from, const std::string& text) {
    lines_.push_back({next_id_, from, text});
    while (lines_.size() > chat_kept) lines_.pop_front();
    return next_id_++;
}

uint32_t ChatChannel::say(const std::string& from, const std::string& text) {
    const std::string line = clean(text, chat_max_length);
    if (line.empty() || from.empty()) return 0;
    return post(from, line);
}

void ChatChannel::arrive(const std::string& name) {
    if (name.empty()) return;
    const bool was = online(name);
    ++on_[name];
    leaving_.erase(name);
    if (!was) post("", std::format("{} has come online.", name));
}

void ChatChannel::depart(const std::string& name, double now) {
    const auto it = on_.find(name);
    if (it == on_.end()) return;
    if (--it->second <= 0) {
        on_.erase(it);
        leaving_[name] = now;
    }
}

void ChatChannel::update(double now) {
    for (auto it = leaving_.begin(); it != leaving_.end();) {
        if (now - it->second >= chat_offline_grace) {
            post("", std::format("{} has gone offline.", it->first));
            it = leaving_.erase(it);
        } else {
            ++it;
        }
    }
}

std::vector<ChatLine> ChatChannel::since(uint32_t id, size_t most) const {
    std::vector<ChatLine> out;
    for (const ChatLine& line : lines_) {
        if (line.id > id) out.push_back(line);
    }
    if (out.size() > most) out.erase(out.begin(), out.end() - std::ptrdiff_t(most));
    return out;
}

bool ChatChannel::online(const std::string& name) const {
    return on_.contains(name) || leaving_.contains(name);
}

} // namespace swbfo::core
