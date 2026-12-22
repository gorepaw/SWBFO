#include "swbfo/core/groups.h"

#include <algorithm>
#include <string_view>

namespace swbfo::core {

GroupRoster::Group* GroupRoster::find_group(const std::string& name) {
    for (Group& g : groups_) {
        if (std::find(g.members.begin(), g.members.end(), name) != g.members.end()) return &g;
    }
    return nullptr;
}

const GroupRoster::Group* GroupRoster::find_group(const std::string& name) const {
    for (const Group& g : groups_) {
        if (std::find(g.members.begin(), g.members.end(), name) != g.members.end()) return &g;
    }
    return nullptr;
}

void GroupRoster::claim_lead(Group& group, const std::string& by) {
    if (group.leader == by) return;
    const auto it = where_.find(group.leader);
    if (it == where_.end() || it->second.empty()) group.leader = by;
}

void GroupRoster::remove_member(Group& group, const std::string& name) {
    std::erase(group.members, name);
    if (group.leader == name && !group.members.empty()) group.leader = group.members.front();
    if (group.members.size() <= 1) {
        const uint32_t id = group.id;
        std::erase_if(groups_, [id](const Group& g) { return g.id == id; });
    }
}

GroupResult GroupRoster::invite(const std::string& from, const std::string& to, double now) {
    std::lock_guard lock(mutex_);
    if (from == to) return GroupResult::self;
    if (find_group(to) != nullptr) return GroupResult::in_group;
    if (Group* g = find_group(from)) {
        claim_lead(*g, from);
        if (g->leader != from) return GroupResult::not_leader;
        if (g->members.size() >= group_max_members) return GroupResult::full;
    }
    invites_[to] = {from, now + group_invite_seconds};
    ++revision_;
    return GroupResult::ok;
}

std::string GroupRoster::invite_for(const std::string& name, double now) const {
    std::lock_guard lock(mutex_);
    const auto it = invites_.find(name);
    return it != invites_.end() && now < it->second.until ? it->second.from : std::string();
}

GroupResult GroupRoster::accept(const std::string& name, double now) {
    std::lock_guard lock(mutex_);
    const auto it = invites_.find(name);
    if (it == invites_.end() || now >= it->second.until) return GroupResult::no_invite;
    const std::string from = it->second.from;
    invites_.erase(it);
    ++revision_;
    if (find_group(name) != nullptr) return GroupResult::in_group;
    if (Group* g = find_group(from)) {
        if (g->members.size() >= group_max_members) return GroupResult::full;
        g->members.push_back(name);
    } else {
        groups_.push_back({next_id_++, from, {from, name}, {}});
    }
    return GroupResult::ok;
}

GroupResult GroupRoster::decline(const std::string& name) {
    std::lock_guard lock(mutex_);
    if (invites_.erase(name) == 0) return GroupResult::no_invite;
    ++revision_;
    return GroupResult::ok;
}

GroupResult GroupRoster::leave(const std::string& name) {
    std::lock_guard lock(mutex_);
    Group* g = find_group(name);
    if (g == nullptr) return GroupResult::not_grouped;
    remove_member(*g, name);
    ++revision_;
    return GroupResult::ok;
}

GroupResult GroupRoster::kick(const std::string& by, const std::string& who) {
    std::lock_guard lock(mutex_);
    Group* g = find_group(by);
    if (g == nullptr) return GroupResult::not_grouped;
    if (by == who) return GroupResult::self;
    claim_lead(*g, by);
    if (g->leader != by) return GroupResult::not_leader;
    if (std::find(g->members.begin(), g->members.end(), who) == g->members.end()) return GroupResult::not_member;
    remove_member(*g, who);
    ++revision_;
    return GroupResult::ok;
}

GroupResult GroupRoster::promote(const std::string& by, const std::string& who) {
    std::lock_guard lock(mutex_);
    Group* g = find_group(by);
    if (g == nullptr) return GroupResult::not_grouped;
    if (by == who) return GroupResult::self;
    claim_lead(*g, by);
    if (g->leader != by) return GroupResult::not_leader;
    if (std::find(g->members.begin(), g->members.end(), who) == g->members.end()) return GroupResult::not_member;
    g->leader = who;
    ++revision_;
    return GroupResult::ok;
}

std::optional<GroupView> GroupRoster::group_of(const std::string& name) const {
    std::lock_guard lock(mutex_);
    const Group* g = find_group(name);
    if (g == nullptr) return std::nullopt;
    return GroupView{g->id, g->leader, g->members};
}

std::string GroupRoster::next_looter(uint32_t group, const std::vector<std::string>& eligible) {
    std::lock_guard lock(mutex_);
    const auto g = std::find_if(groups_.begin(), groups_.end(), [group](const Group& x) { return x.id == group; });
    if (g == groups_.end() || g->members.empty()) return {};
    const auto last = std::find(g->members.begin(), g->members.end(), g->last_looter);
    const size_t start = last == g->members.end() ? 0 : size_t(last - g->members.begin()) + 1;
    for (size_t i = 0; i < g->members.size(); ++i) {
        const std::string& m = g->members[(start + i) % g->members.size()];
        if (std::find(eligible.begin(), eligible.end(), m) != eligible.end()) {
            g->last_looter = m;
            return m;
        }
    }
    return {};
}

void GroupRoster::present(const std::string& name, const std::string& where) {
    std::lock_guard lock(mutex_);
    if (name.empty()) return;
    where_[name] = where;
    ++revision_;
    ++social_revision_;
}

void GroupRoster::absent(const std::string& name, const std::string& where) {
    std::lock_guard lock(mutex_);
    const auto it = where_.find(name);
    // (Arrived somewhere else already: the old server's goodbye comes late.)
    if (it == where_.end() || it->second != where) return;
    where_.erase(it);
    ++revision_;
    ++social_revision_;
}

std::string GroupRoster::where(const std::string& name) const {
    std::lock_guard lock(mutex_);
    const auto it = where_.find(name);
    return it == where_.end() ? std::string() : it->second;
}

namespace {

bool same_name_any_case(std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) { return lower(x) == lower(y); });
}

bool listed(const std::vector<std::string>& names, const std::string& name) {
    return std::any_of(names.begin(), names.end(), [&](const std::string& n) { return same_name_any_case(n, name); });
}

} // namespace

bool GroupRoster::has_social(const std::string& name) const {
    std::lock_guard lock(mutex_);
    return social_.contains(name);
}

void GroupRoster::set_social(const std::string& name, SocialLists lists) {
    std::lock_guard lock(mutex_);
    if (name.empty()) return;
    social_[name] = std::move(lists);
    ++social_revision_;
}

SocialLists GroupRoster::social(const std::string& name) const {
    std::lock_guard lock(mutex_);
    const auto it = social_.find(name);
    return it == social_.end() ? SocialLists{} : it->second;
}

bool GroupRoster::ignores(const std::string& who, const std::string& whom) const {
    std::lock_guard lock(mutex_);
    const auto it = social_.find(who);
    return it != social_.end() && listed(it->second.ignores, whom);
}

bool GroupRoster::befriends(const std::string& who, const std::string& whom) const {
    std::lock_guard lock(mutex_);
    const auto it = social_.find(who);
    return it != social_.end() && listed(it->second.friends, whom);
}

} // namespace swbfo::core
