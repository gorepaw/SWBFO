#include "swbfo/core/npc_special.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

#include "swbfo/core/ini.h"

namespace swbfo::core {

std::optional<SpecialDelivery> special_delivery_from_name(std::string_view name) {
    if (name == "melee") return SpecialDelivery::melee;
    if (name == "area") return SpecialDelivery::area;
    if (name == "ranged") return SpecialDelivery::ranged;
    if (name == "shot") return SpecialDelivery::shot;
    if (name == "marker") return SpecialDelivery::marker;
    if (name == "field") return SpecialDelivery::field;
    if (name == "heal") return SpecialDelivery::heal;
    if (name == "trap") return SpecialDelivery::trap;
    if (name == "buff") return SpecialDelivery::buff;
    return std::nullopt;
}

std::string_view special_delivery_name(SpecialDelivery delivery) {
    switch (delivery) {
    case SpecialDelivery::melee: return "melee";
    case SpecialDelivery::area: return "area";
    case SpecialDelivery::ranged: return "ranged";
    case SpecialDelivery::shot: return "shot";
    case SpecialDelivery::marker: return "marker";
    case SpecialDelivery::field: return "field";
    case SpecialDelivery::heal: return "heal";
    case SpecialDelivery::trap: return "trap";
    case SpecialDelivery::buff: return "buff";
    }
    return "melee";
}

std::optional<uint8_t> special_clip_from_name(std::string_view name) {
    if (name == "attack") return pose_attack;
    if (name == "special_1") return pose_special_1;
    if (name == "special_2") return pose_special_2;
    if (name == "ranged") return pose_ranged;
    return std::nullopt;
}

NpcSpecialBook NpcSpecialBook::load(const std::filesystem::path& path) {
    return parse_sections_(Ini::load(path), path.string());
}

NpcSpecialBook NpcSpecialBook::parse(std::string_view text, const std::string& where) {
    return parse_sections_(Ini::parse(text), where);
}

NpcSpecialBook NpcSpecialBook::parse_sections_(const Ini& ini, const std::string& where) {
    NpcSpecialBook book;
    for (const Ini::Section& s : ini.sections()) {
        if (s.name == "spit") {
            CreatureSpit spit;
            spit.id = s.get("Id").value_or("");
            if (spit.id.empty()) throw std::runtime_error(where + ": [spit] needs Id");
            if (book.spit_index(spit.id)) throw std::runtime_error(where + ": " + spit.id + " twice");
            spit.bolt = s.get("Bolt").value_or("");
            spit.hit = s.get("Hit").value_or("");
            spit.fire_effect = s.get("FireEffect").value_or("");
            spit.hit_effect = s.get("HitEffect").value_or("");
            if (book.spits_.size() >= max_spits) throw std::runtime_error(where + ": too many [spit]s");
            book.spits_.push_back(std::move(spit));
            continue;
        }
        if (s.name != "npc_special") continue;
        NpcSpecial n;
        n.id = s.get("Id").value_or("");
        if (n.id.empty()) throw std::runtime_error(where + ": [npc_special] needs Id");
        if (book.find(n.id) != nullptr) throw std::runtime_error(where + ": " + n.id + " twice");
        n.name = s.get("Name").value_or(n.id);
        if (const auto also = s.get("Also")) {
            std::string_view rest = *also;
            while (!rest.empty()) {
                const size_t comma = rest.find(',');
                std::string_view item = rest.substr(0, comma);
                while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
                while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
                if (!item.empty()) {
                    if (book.find(item) != nullptr) throw std::runtime_error(where + ": " + std::string(item) + " twice");
                    n.also.emplace_back(item);
                }
                if (comma == rest.npos) break;
                rest.remove_prefix(comma + 1);
            }
        }
        if (const auto d = s.get("Delivery")) {
            const auto parsed = special_delivery_from_name(*d);
            if (!parsed) throw std::runtime_error(where + ": " + n.id + ": Delivery " + *d + "?");
            n.delivery = *parsed;
        }
        if (const auto c = s.get("Clip")) {
            const auto parsed = special_clip_from_name(*c);
            if (!parsed) throw std::runtime_error(where + ": " + n.id + ": Clip " + *c + "?");
            n.clip = *parsed;
        } else if (n.delivery == SpecialDelivery::ranged) {
            n.clip = pose_ranged;
        } else if (n.delivery == SpecialDelivery::area) {
            n.clip = pose_special_2;
        }
        if (const auto t = s.get("DamageType")) {
            n.damage_type = damage_type_from_name(*t);
            if (!n.damage_type) throw std::runtime_error(where + ": " + n.id + ": DamageType " + *t + "?");
        }
        n.windup = std::clamp(s.number("Windup", n.delivery == SpecialDelivery::shot ? 3.0 : 0.6), 0.0, 5.0);
        n.cooldown = std::max(1.0, s.number("Cooldown", 12));
        n.damage = std::max(0.0, s.number("Damage", 1));
        n.rank_damage = std::max(0.0, s.number("RankDamage", 0.15));
        n.reach = std::max(0.0, s.number("Reach", 0));
        n.radius = std::max(0.0, s.number("Radius", n.delivery == SpecialDelivery::area ? 6 : 0));
        n.speed = std::max(5.0, s.number("Speed", 22));
        n.chance = std::clamp(s.number("Chance", 1), 0.0, 1.0);
        n.knockback = std::max(0.0, s.number("Knockback", 0));
        n.stagger = std::max(0.0, s.number("Stagger", 0));
        n.dizzy = std::max(0.0, s.number("Dizzy", 0));
        n.blind = std::max(0.0, s.number("Blind", 0));
        n.intimidate = std::max(0.0, s.number("Intimidate", 0));
        n.snare = std::clamp(s.number("Snare", 1), 0.05, 1.0);
        n.snare_time = std::max(0.0, s.number("SnareTime", 0));
        n.energy = std::max(0.0, s.number("Energy", 0));
        n.dot = s.get("Dot").value_or("");
        if (!n.dot.empty() && n.dot != "poison" && n.dot != "disease" && n.dot != "bleed" && n.dot != "fire" &&
            n.dot != "acid") {
            throw std::runtime_error(where + ": " + n.id + ": Dot " + n.dot + "?");
        }
        n.dot_damage = std::max(0.0, s.number("DotDamage", 0));
        n.dot_time = std::max(0.0, s.number("DotTime", 0));
        if (const auto t = s.get("DotType")) {
            const auto parsed = damage_type_from_name(*t);
            if (!parsed) throw std::runtime_error(where + ": " + n.id + ": DotType " + *t + "?");
            n.dot_type = *parsed;
        } else {
            n.dot_type = n.dot == "bleed" ? DamageType::ballistic : n.dot == "fire" ? DamageType::laser : DamageType::bio;
        }
        n.max_health = std::clamp(s.number("MaxHealth", 1), 0.3, 1.0);
        // E3's.
        n.duration = std::clamp(s.number("Duration", n.delivery == SpecialDelivery::field ? 8 : 0), 0.0, 60.0);
        n.heal = std::clamp(s.number("Heal", 0), 0.0, 1.0);
        if (const auto each = s.get("Each")) n.each = *each == "yes" || *each == "true" || *each == "1";
        n.look = s.get("Look").value_or(n.delivery == SpecialDelivery::marker ? "strike"
                                        : n.delivery == SpecialDelivery::field ? "zone_fire" : "");
        if ((n.delivery == SpecialDelivery::marker || n.delivery == SpecialDelivery::field) && n.radius <= 0) n.radius = 3;
        if (n.delivery == SpecialDelivery::heal && n.radius <= 0) n.radius = 20;
        n.spread = std::clamp(s.number("Spread", 0), 0.0, 40.0);
        n.trap_health = std::max(1.0, s.number("TrapHealth", 400));
        n.trap_time = std::clamp(s.number("TrapTime", 6), 0.5, 30.0);
        n.reflect = std::clamp(s.number("Reflect", 0), 0.0, 2.0);
        if (const auto c = s.get("Cloak")) n.cloak = *c == "yes" || *c == "true" || *c == "1";
        if (n.delivery == SpecialDelivery::buff && n.duration <= 0) n.duration = 8;
        book.specials_.push_back(std::move(n));
    }
    return book;
}

const NpcSpecial* NpcSpecialBook::find(std::string_view id) const {
    for (const NpcSpecial& s : specials_) {
        if (s.id == id || std::find(s.also.begin(), s.also.end(), id) != s.also.end()) return &s;
    }
    return nullptr;
}

std::optional<size_t> NpcSpecialBook::spit_index(std::string_view id) const {
    for (size_t i = 0; i < spits_.size(); ++i) {
        if (spits_[i].id == id) return i;
    }
    return std::nullopt;
}

std::optional<SpecialUse> NpcSpecialBook::resolve(std::string_view entry) const {
    const auto index = [&](const NpcSpecial* s) { return size_t(s - specials_.data()); };
    if (const NpcSpecial* s = find(entry)) return SpecialUse{index(s), 1};
    size_t digits = entry.size();
    while (digits > 0 && std::isdigit(static_cast<unsigned char>(entry[digits - 1]))) --digits;
    if (digits == entry.size() || digits == 0) return std::nullopt;
    if (const NpcSpecial* s = find(entry.substr(0, digits))) {
        int rank = 0;
        for (const char c : entry.substr(digits)) rank = rank * 10 + (c - '0');
        return SpecialUse{index(s), std::clamp(rank, 1, 9)};
    }
    return std::nullopt;
}

std::vector<SpecialUse> NpcSpecialBook::resolve_all(std::span<const std::string> entries) const {
    std::vector<SpecialUse> out;
    for (const std::string& e : entries) {
        if (const auto use = resolve(e)) {
            // (The same special twice, at two ranks: the higher.)
            auto same = std::find_if(out.begin(), out.end(), [&](const SpecialUse& u) { return u.special == use->special; });
            if (same == out.end()) {
                out.push_back(*use);
            } else {
                same->rank = std::max(same->rank, use->rank);
            }
        }
    }
    return out;
}

uint16_t state_look_bits(std::string_view id) {
    using namespace state_look;
    if (id == "npc:stun" || id == "npc:stagger") return stunned;
    if (id == "npc:dizzy") return dizzy;
    if (id == "npc:intimidate") return intimidated;
    if (id == "npc:knockdown") return knocked_down;
    if (id == "npc:poison" || id == "npc:acid" || id == "hit:poisoned") return poisoned;
    if (id == "npc:disease") return diseased;
    if (id == "npc:bleed" || id == "hit:bleeding") return bleeding;
    if (id == "npc:fire" || id == "hit:burning") return burning;
    if (id == "npc:blind") return blinded;
    return 0;
}

}  // namespace swbfo::core
