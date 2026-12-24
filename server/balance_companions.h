// The balance simulator's companions (docs/COMPANIONS.md, Phase 6): what a
// bot fields when a run gives it one, in the open world (balance_hunt.cpp)
// and in battles (balance.cpp).
#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/profession.h"
#include "swbfo/core/specialist.h"

namespace swbfo::balance {

// A companion as a run fields it: Mk `mark`, Standard, Balanced, no sockets,
// and an even spread of companion perks (A at Mk I, B at II, C at III, A at
// IV ...), every behavior on. Phase 6's budget is sized on this companion.
inline core::CompanionRecord sim_companion(const core::CompanionTemplate& tpl, int mark) {
    core::CompanionRecord r;
    r.id = 1;
    r.template_id = tpl.id;
    r.name = tpl.name;
    r.origin = tpl.kind == core::CompanionKind::droid ? "assembled" : "hatched";
    r.mark = std::clamp(mark, 0, core::companion_max_mark);
    r.grade = core::ItemGrade::standard;
    r.lean = core::CompanionLean::balanced;
    for (int t = 0; t < r.mark && t < core::companion_perk_tiers; ++t) r.perks[size_t(t)] = uint8_t(t % 3 + 1);
    return r;
}

// Its handling profession (Creature Handler, Droid Operations) at `level`,
// licensed (its first tier's first perk), as a player who fields it has it.
inline core::ProfessionProgress sim_handler(const core::ProfessionBook& book, const core::CompanionTemplate& tpl,
                                            int level) {
    core::ProfessionProgress p;
    p.id = tpl.kind == core::CompanionKind::droid ? "droid_operations" : "creature_handler";
    p.xp = book.xp_for_level(level);
    if (const core::ProfessionDef* def = book.find(p.id)) {
        for (const core::ProfessionPerkDef& perk : def->perks) {
            if (perk.level == def->first_perk_level) {
                p.perks.push_back(perk.id);
                break;
            }
        }
    }
    return p;
}

// The templates a run's --companions names: ids, "tactical" (every kind that
// may go into a battle) or "all".
inline std::vector<const core::CompanionTemplate*> sim_companion_kinds(const core::SpecialistBook& book,
                                                                        const std::vector<std::string>& names) {
    std::vector<const core::CompanionTemplate*> out;
    for (const std::string& name : names) {
        if (name == "all" || name == "tactical") {
            for (const core::CompanionTemplate& t : book.companions()) {
                if (name == "all" || t.tactical()) out.push_back(&t);
            }
        } else if (const core::CompanionTemplate* t = book.companion(name)) {
            out.push_back(t);
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    std::sort(out.begin(), out.end(), [](auto* a, auto* b) { return a->id < b->id; });
    return out;
}

}  // namespace swbfo::balance
