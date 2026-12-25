// Player cities' rules (docs/HOUSING.md, Part 6; H8a): ranks by citizens,
// limits by rank, a week's rank update, city names.

#include "swbfo/core/cities.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <map>
#include <mutex>
#include <stdexcept>

namespace swbfo::core {

void CityRules::load(const std::filesystem::path& file) { parse(Ini::load(file), file.string()); }

void CityRules::parse(const Ini& ini, const std::string& where) {
    if (const Ini::Section* city = ini.section("city")) {
        citizen_scale = city->number("CitizenScale", citizen_scale);
        founding_hours = city->number("FoundingHours", founding_hours);
        campaigner_hours = city->number("CampaignerHours", campaigner_hours);
        town_distance = city->number("TownDistance", town_distance);
        update_seconds = int64_t(city->number("UpdateDays", double(update_seconds) / 86400) * 86400);
        civic_limit = int(city->number("CivicLimit", civic_limit));
        warning_seconds = int64_t(city->number("WarningDays", double(warning_seconds) / 86400) * 86400);
        registered_upkeep = int64_t(city->number("RegisteredUpkeep", double(registered_upkeep)));
        max_income_tax = int(city->number("MaxIncomeTax", max_income_tax));
        max_property_tax = int(city->number("MaxPropertyTax", max_property_tax));
        max_sales_tax = int(city->number("MaxSalesTax", max_sales_tax));
        max_travel_fee = int(city->number("MaxTravelFee", max_travel_fee));
        term_seconds = int64_t(city->number("TermDays", double(term_seconds) / 86400) * 86400);
        max_candidates = int(city->number("MaxCandidates", max_candidates));
        max_militia = int(city->number("MaxMilitia", max_militia));
        max_bans = int(city->number("MaxBans", max_bans));
        max_permits = int(city->number("MaxPermits", max_permits));
        specialization_rank = int(city->number("SpecializationRank", specialization_rank));
        specialization_cooldown =
            int64_t(city->number("SpecializationDays", double(specialization_cooldown) / 86400) * 86400);
        settlement_radius = city->number("SettlementRadius", settlement_radius);
        settlement_houses = int(city->number("SettlementHouses", settlement_houses));
        settlement_wage = city->number("SettlementWage", settlement_wage);
        villager_upkeep = city->number("VillagerUpkeep", villager_upkeep);
        villager_citizen = city->number("VillagerCitizen", villager_citizen);
        appeal_seconds = int64_t(city->number("AppealDays", double(appeal_seconds) / 86400) * 86400);
    }
    std::vector<CityRank> read;
    for (const Ini::Section& section : ini.sections()) {
        if (section.name != "rank") continue;
        CityRank r;
        r.name = section.get("Name").value_or("");
        r.citizens = int(section.number("Citizens", 0));
        r.radius = section.number("Radius", 0);
        r.gardens = int(section.number("Gardens", 0));
        r.upkeep = int64_t(section.number("Upkeep", 0));
        if (r.name.empty() || r.citizens <= 0 || r.radius <= 0) {
            throw std::runtime_error(where + ": a [rank] needs Name, Citizens and Radius");
        }
        if (!read.empty() && (r.citizens <= read.back().citizens || r.radius < read.back().radius)) {
            throw std::runtime_error(where + ": [rank]s go up in Citizens and Radius");
        }
        read.push_back(std::move(r));
    }
    if (!read.empty()) ranks = std::move(read);
    std::vector<CitySpecialization> specs;
    for (const Ini::Section& section : ini.sections()) {
        if (section.name != "specialization") continue;
        CitySpecialization s;
        s.id = section.get("Id").value_or("");
        s.name = section.get("Name").value_or("");
        s.perk = section.get("Perk").value_or("");
        s.effect = section.get("Effect").value_or("");
        s.upkeep = int64_t(section.number("Upkeep", 0));
        s.value = section.number("Value", 0);
        if (s.id.empty() || s.name.empty() || s.perk.empty()) {
            throw std::runtime_error(where + ": a [specialization] needs Id, Name and Perk");
        }
        for (const CitySpecialization& o : specs) {
            if (o.id == s.id) throw std::runtime_error(where + ": [specialization] " + s.id + " twice");
        }
        specs.push_back(std::move(s));
    }
    if (!specs.empty()) specializations = std::move(specs);
    if (citizen_scale <= 0 || founding_hours <= 0 || campaigner_hours <= 0 || update_seconds <= 0 ||
        civic_limit <= 0 || warning_seconds <= 0 || settlement_radius <= 0 || settlement_houses <= 0 ||
        villager_upkeep < 0 || villager_citizen < 0 || appeal_seconds < 0) {
        throw std::runtime_error(where + ": [city] CitizenScale, FoundingHours, CampaignerHours, UpdateDays, "
                                         "CivicLimit, WarningDays, SettlementRadius and SettlementHouses are > 0; "
                                         "VillagerUpkeep, VillagerCitizen and AppealDays >= 0");
    }
}

int CityRules::citizens_for(int rank) const {
    if (rank <= 0 || ranks.empty()) return 0;
    const CityRank& r = ranks[size_t(std::min(rank, max_rank()) - 1)];
    // (Rounded up, but 3.0000001 is 3.)
    return std::max(1, int(std::ceil(r.citizens * citizen_scale - 1e-6)));
}

double CityRules::radius(int rank) const {
    if (rank <= 0) return settlement_radius;  // (H11: a settlement's)
    if (ranks.empty()) return 0;
    return ranks[size_t(std::clamp(rank, 1, max_rank()) - 1)].radius;
}

std::string CityRules::rank_name(int rank) const {
    if (rank == 0) return "Settlement";  // (H11)
    if (rank < 1 || rank > max_rank()) return "Founding";
    return ranks[size_t(rank - 1)].name;
}

int64_t CityRules::weekly_upkeep(int rank, bool registered) const {
    if (ranks.empty()) return 0;
    return ranks[size_t(std::clamp(rank, 1, max_rank()) - 1)].upkeep + (registered ? registered_upkeep : 0);
}

int CityRules::max_tax(std::string_view tax) const {
    if (tax == "income") return max_income_tax;
    if (tax == "property") return max_property_tax;
    if (tax == "sales") return max_sales_tax;
    if (tax == "travel") return max_travel_fee;
    return -1;
}

const CitySpecialization* CityRules::specialization(std::string_view id) const {
    if (id.empty()) return nullptr;
    for (const CitySpecialization& s : specializations) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

int CityRules::gardens(int rank) const {
    if (rank < 1 || ranks.empty()) return 0;
    return ranks[size_t(std::min(rank, max_rank()) - 1)].gardens;
}

CivicService civic_service(std::string_view function) {
    // Each does what its town equivalent does (docs/HOUSING.md, Civic structures).
    if (function == "bank") return {"bank", "Bank"};
    if (function == "cloning") return {"cloning", "Cloning Facility"};
    if (function == "hospital") return {"clinic", "Medical Center"};
    if (function == "shuttleport") return {"travel", "Shuttleport"};
    if (function == "garage") return {"garage", "Garage"};
    if (function == "cantina") return {"gambling", "Sabacc Table"};  // (a cantina's table: its name says Sabacc)
    return {};
}

bool civic_venue(std::string_view function) { return function == "cantina" || function == "theater"; }

std::shared_ptr<const CityRules> shared_city_rules(const std::filesystem::path& file) {
    static std::mutex mutex;
    static std::map<std::string, std::weak_ptr<const CityRules>> cache;
    const std::lock_guard lock(mutex);
    std::error_code ec;
    const std::string key = std::filesystem::weakly_canonical(file, ec).string();
    if (auto kept = cache[key].lock()) return kept;
    auto rules = std::make_shared<CityRules>();
    rules->load(file);
    cache[key] = rules;
    return rules;
}

int supported_rank(const CityRules& rules, int citizens) {
    int rank = 0;
    for (int r = 1; r <= rules.max_rank(); ++r) {
        if (citizens >= rules.citizens_for(r)) rank = r;
    }
    return rank;
}

int next_city_rank(const CityRules& rules, int rank, int citizens) {
    const int want = std::max(1, supported_rank(rules, citizens));
    if (want > rank) return std::min(rank + 1, rules.max_rank());
    if (want < rank) return std::max(rank - 1, 1);
    return rank;
}

bool in_city(const CityRules& rules, const City& city, Vec3 point) {
    return std::hypot(point.x - city.center.x, point.z - city.center.z) <= rules.radius(city.rank);
}

std::vector<CityTally> count_city_votes(const City& city, std::span<const uint64_t> voters) {
    std::vector<CityTally> tally;
    tally.push_back({city.mayor, city.mayor_name, 0});
    for (const CityPerson& p : city.candidates) {
        if (p.id != city.mayor) tally.push_back({p.id, p.name, 0});
    }
    for (const CityVote& v : city.votes) {
        if (std::find(voters.begin(), voters.end(), v.voter) == voters.end()) continue;
        for (CityTally& t : tally) {
            if (t.id == v.candidate) ++t.votes;
        }
    }
    return tally;
}

uint64_t city_election_winner(const City& city, std::span<const CityTally> tally) {
    const CityTally* best = nullptr;
    for (const CityTally& t : tally) {
        if (t.id == 0) continue;
        // (Strictly more to take it: the mayor, first, keeps a tie; then whoever stood first.)
        if (best == nullptr || t.votes > best->votes) best = &t;
    }
    if (best == nullptr) return 0;
    // The mayor keeps a tie even when not first in the list.
    for (const CityTally& t : tally) {
        if (t.id == city.mayor && t.votes == best->votes) return city.mayor;
    }
    return best->id;
}

std::string city_name_problem(std::string_view name) {
    if (name.size() < 3 || name.size() > 24) return "A city's name is 3 to 24 characters.";
    if (!std::isalpha(static_cast<unsigned char>(name.front()))) return "A city's name starts with a letter.";
    if (name.back() == ' ') return "A city's name doesn't end in a space.";
    char last = 0;
    for (const char c : name) {
        const auto u = static_cast<unsigned char>(c);
        if (!std::isalpha(u) && c != ' ' && c != '\'' && c != '-') {
            return "A city's name takes letters, spaces, apostrophes and hyphens.";
        }
        if (c == ' ' && last == ' ') return "A city's name has one space between words.";
        last = c;
    }
    return {};
}

bool same_city_name(std::string_view a, std::string_view b) {
    const auto squash = [](std::string_view s) {
        std::string out;
        for (const char c : s) {
            if (c != ' ') out += char(std::tolower(static_cast<unsigned char>(c)));
        }
        return out;
    };
    return squash(a) == squash(b);
}

void add_to_ledger(std::vector<CityLedgerLine>& ledger, int64_t now, std::string_view kind, std::string_view who,
                   double amount) {
    if (std::abs(amount) < 1e-9) return;
    const int64_t day = now / 86400;
    std::erase_if(ledger, [&](const CityLedgerLine& l) { return l.day <= day - city_ledger_days; });
    const auto same = std::find_if(ledger.rbegin(), ledger.rend(), [&](const CityLedgerLine& l) {
        return l.day == day && l.kind == kind && l.who == who;
    });
    if (same != ledger.rend()) {
        same->amount += amount;
        return;
    }
    ledger.push_back({day, std::string(kind), std::string(who), amount});
    if (ledger.size() > max_city_ledger) ledger.erase(ledger.begin(), ledger.end() - std::ptrdiff_t(max_city_ledger));
}

std::string city_ledger_text(const std::vector<CityLedgerLine>& ledger) {
    std::string out;
    for (const CityLedgerLine& l : ledger) {
        std::string who = l.who;
        for (char& c : who) {
            if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        }
        out += std::to_string(l.day) + '\t' + l.kind + '\t' + who + '\t' + std::format("{:.4f}", l.amount) + '\n';
    }
    return out;
}

std::vector<CityLedgerLine> parse_city_ledger(std::string_view text) {
    std::vector<CityLedgerLine> out;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        std::vector<std::string_view> fields;
        for (size_t at = 0;;) {
            const size_t tab = line.find('\t', at);
            fields.push_back(line.substr(at, tab == std::string_view::npos ? std::string_view::npos : tab - at));
            if (tab == std::string_view::npos) break;
            at = tab + 1;
        }
        if (fields.size() != 4 || fields[1].empty()) continue;
        try {
            CityLedgerLine l;
            l.day = std::stoll(std::string(fields[0]));
            l.kind = std::string(fields[1]);
            l.who = std::string(fields[2]);
            l.amount = std::stod(std::string(fields[3]));
            out.push_back(std::move(l));
        } catch (const std::exception&) {
        }
    }
    return out;
}

// --- H11: appeals to the Galactic Senate ---

std::string clean_appeal_text(std::string_view text, size_t most) {
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '\n' || c == '\t') {
            out += ' ';
        } else if (u >= 32 && u != 127) {
            out += c;
        }
    }
    const size_t first = out.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    out = out.substr(first, out.find_last_not_of(' ') - first + 1);
    if (out.size() > most) {
        out.resize(most);
        // (Not halfway through a character's UTF-8 bytes.)
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
        if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
    }
    return out;
}

namespace {

constexpr char appeal_field = '\x1f';
constexpr char appeal_record = '\x1e';

} // namespace

std::string senate_appeals_text(const std::vector<SenateAppeal>& appeals) {
    std::string out;
    const auto field = [&](std::string_view text) {
        out += clean_appeal_text(text, max_appeal_argument);
        out += appeal_field;
    };
    for (const SenateAppeal& a : appeals) {
        out += std::format("{}{}{}{}{}{}{}{}", a.id, appeal_field, a.filed_at, appeal_field, a.account, appeal_field,
                           a.character, appeal_field);
        field(a.name);
        field(a.planet);
        out += std::format("{}{}", a.structure, appeal_field);
        field(a.villager);
        field(a.place);
        field(a.reason);
        field(a.argument);
        out += std::format("{}{}{}{}", a.ruling, appeal_field, a.ruled_at, appeal_field);
        field(a.judge);
        out += a.closed ? '1' : '0';
        out += appeal_record;
    }
    return out;
}

std::vector<SenateAppeal> parse_senate_appeals(std::string_view text) {
    std::vector<SenateAppeal> out;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find(appeal_record, at);
        if (end == std::string_view::npos) end = text.size();
        const std::string_view record = text.substr(at, end - at);
        at = end + 1;
        std::vector<std::string> f;
        size_t from = 0;
        while (true) {
            const size_t cut = record.find(appeal_field, from);
            f.emplace_back(record.substr(from, cut == std::string_view::npos ? std::string_view::npos : cut - from));
            if (cut == std::string_view::npos) break;
            from = cut + 1;
        }
        if (f.size() != 15) continue;
        try {
            SenateAppeal a;
            a.id = std::stoull(f[0]);
            a.filed_at = std::stoll(f[1]);
            a.account = std::stoull(f[2]);
            a.character = std::stoull(f[3]);
            a.name = f[4];
            a.planet = f[5];
            a.structure = std::stoull(f[6]);
            a.villager = f[7];
            a.place = f[8];
            a.reason = f[9];
            a.argument = f[10];
            a.ruling = std::stoll(f[11]);
            a.ruled_at = std::stoll(f[12]);
            a.judge = f[13];
            a.closed = f[14] == "1";
            if (a.id == 0) continue;
            out.push_back(std::move(a));
        } catch (const std::exception&) {
            // (Skipped.)
        }
    }
    return out;
}

} // namespace swbfo::core
