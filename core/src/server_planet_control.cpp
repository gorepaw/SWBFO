// Planet control (docs/PLANET_CONTROL.md; bug report 127): the side
// that wins a planet's city battle holds the planet until another side wins
// one there, and its players get the planet's buff all over the galaxy.

#include <algorithm>
#include <cctype>
#include <format>

#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

// A player's character (not a bot: city battles' bots get no planet buffs,
// so a planet's holder doesn't snowball its next battles through them).
bool buffed_player(const auto& client) { return !client.bot && !client.bot_ticketed && client.character != 0; }

std::string capitalized(std::string_view text) {
    std::string out(text);
    if (!out.empty()) out[0] = char(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

} // namespace

PlanetHold GameServer::planet_hold() {
    if (!planet_hold_) {
        PlanetHold hold;
        hold.planet = config_.planet;
        if (store_ != nullptr && !config_.planet.empty() && !config_.instance) {
            try {
                hold = decode_planet_hold(config_.planet, store_->get_extra(0, planet_control_key(config_.planet)));
            } catch (const std::exception& error) {
                say(std::format("planet control load error: {}", error.what()));
            }
        }
        planet_hold_ = hold;
    }
    return *planet_hold_;
}

void GameServer::hold_planet(int side) {
    if (config_.planet.empty() || conquest_ || config_.instance) return;
    PlanetHold hold = planet_hold();
    if (side < 0 || side >= pvp_side_count) side = -1;
    if (hold.side == side) return;  // kept: held since it was taken
    hold.side = side;
    hold.since = side >= 0 ? wall_now() : 0;
    planet_hold_ = hold;
    if (store_ != nullptr) {
        try {
            store_->set_extra(0, planet_control_key(config_.planet), encode_planet_hold(hold));
        } catch (const std::exception& error) {
            say(std::format("planet control save error: {}", error.what()));
        }
    }
    say(std::format("planet control: {} held by {}", config_.planet, pvp_side_name(side)));
    update_planet_control();  // (told here at once; the other planets within a second)
}

std::string GameServer::hold_planet_command(const std::string& wanted) {
    if (config_.planet.empty() || conquest_ || config_.instance) return "There's no planet to hold here.";
    std::string w;
    for (const char c : wanted) {
        if (c != ' ') w += char(std::tolower(static_cast<unsigned char>(c)));
    }
    int side = -2;
    if (w == "none" || w == "0") side = -1;
    else if (w.size() == 1 && w[0] >= '1' && w[0] <= '4') side = w[0] - '1';
    else if (const int named = pvp_side_of(w); named >= 0) side = named;  // ("imperial", "cis"...)
    else if (!w.empty()) {
        for (int s = 0; s < pvp_side_count; ++s) {
            if (pvp_side_key(s).starts_with(w)) side = s;
        }
    }
    if (side == -2) return "No such side: 1-4, a side's name, or none.";
    hold_planet(side);
    return side >= 0 ? std::format("{} now holds {}.", capitalized(pvp_side_name(side)), config_.planet)
                     : std::format("No one holds {} now.", config_.planet);
}

void GameServer::update_planet_control() {
    std::vector<PlanetHold> holds;
    if (galaxy_control) holds = galaxy_control();
    else if (!config_.planet.empty() && !config_.instance) holds.push_back(planet_hold());
    if (!galaxy_holds_known_ || holds != galaxy_holds_) {
        if (galaxy_holds_known_) {
            // Every planet that changed hands, told to everyone here.
            for (const PlanetHold& h : holds) {
                const auto was = std::find_if(galaxy_holds_.begin(), galaxy_holds_.end(),
                                              [&](const PlanetHold& o) { return o.planet == h.planet; });
                if (was != galaxy_holds_.end() && was->side == h.side) continue;
                const PlanetBuff* buff = planet_buff(h.planet);
                if (h.side < 0 || buff == nullptr) continue;
                const std::string text =
                    std::format("{} now holds {}: its players get {} ({}) across the galaxy until another side "
                                "wins a battle there.",
                                capitalized(pvp_side_name(h.side)), h.planet, buff->name, buff->detail);
                for (Client& c : clients_) {
                    if (buffed_player(c)) notify(c.entity, text);
                }
            }
        }
        galaxy_holds_ = std::move(holds);
        galaxy_holds_known_ = true;
        for (Client& c : clients_) {  // (the holders ride with SpecialistSync)
            ++c.spec.revision;
            c.spec.sync_tick = 0;
        }
    }
    for (Client& c : clients_) match_planet_buffs(c);
}

// The planet buffs a player has: those of each planet their side holds
// (planet_buff_side), and no others. Effects end with a death; they're back
// at the next pass after the respawn.
void GameServer::match_planet_buffs(Client& client) {
    std::vector<TimedEffect> wanted;
    if (buffed_player(client) && client.life == Life::alive) {
        const int side = planet_buff_side(client.pvp.flagged() ? client.pvp.side : -1, client.reputation);
        for (const PlanetHold& h : galaxy_holds_) {
            const PlanetBuff* buff = planet_buff(h.planet);
            if (side < 0 || h.side != side || buff == nullptr) continue;
            TimedEffect e;
            e.id = planet_effect_id(h.planet);
            e.name = std::format("{} ({})", buff->name, h.planet);
            e.remaining = e.duration = award_effect_seconds;  // (no time shown: it lasts while held)
            e.modifiers = buff->modifiers;
            wanted.push_back(std::move(e));
        }
    }
    bool removed = false;
    std::erase_if(client.spec.effects, [&](const TimedEffect& e) {
        if (!is_planet_effect(e.id)) return false;
        const bool keep = std::any_of(wanted.begin(), wanted.end(), [&](const TimedEffect& w) {
            return w.id == e.id && w.modifiers == e.modifiers && w.name == e.name;
        });
        removed |= !keep;
        return !keep;
    });
    if (removed) {
        refresh_effect_gear(client);
        ++client.spec.revision;
        client.spec.sync_tick = 0;
    }
    for (TimedEffect& w : wanted) {
        const bool has = std::any_of(client.spec.effects.begin(), client.spec.effects.end(),
                                     [&](const TimedEffect& e) { return e.id == w.id; });
        if (!has) give_effect(client, std::move(w));
    }
}

} // namespace swbfo::core
