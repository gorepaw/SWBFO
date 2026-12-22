#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace swbfo::core {

// Players' groups (docs/DESIGN.md, Groups): up to group_max_members, one
// leader, kept by character name. One roster is shared by every server in
// the process (the planets' and their battles'), as the chat is: a group
// holds across a trip to another planet or into a battle. Its servers may
// be on threads of their own: each call is one at a time. Nothing's saved:
// a restart breaks every group up.
inline constexpr size_t group_max_members = 20;
inline constexpr double group_invite_seconds = 60;

enum class GroupResult : uint8_t {
    ok,
    self,         // inviting (kicking, promoting) yourself
    in_group,     // they're in a group already (or you are, for a join)
    full,         // group_max_members
    not_leader,   // only the leader invites, kicks, passes the lead
    no_invite,    // none waiting (or it ran out)
    not_grouped,  // you're in no group
    not_member,   // they aren't in yours
};

// A character's friends and the players they ignore (docs/SOCIAL.md: /friend,
// /ignore), by character name as written, in the order added. One-way: a
// friend needn't have you; seeing each other on the map takes both.
inline constexpr size_t friends_max = 100;
inline constexpr size_t ignores_max = 100;
struct SocialLists {
    std::vector<std::string> friends;
    std::vector<std::string> ignores;

    friend bool operator==(const SocialLists&, const SocialLists&) = default;
};

struct GroupView {
    uint32_t id = 0;
    std::string leader;
    std::vector<std::string> members;  // in the order they joined (the leader among them)
};

class GroupRoster {
public:
    // `from` asks `to` (their name as written) to join their group, or to
    // start one with them. Only a group's leader invites; a leader who's
    // nowhere (where() empty) loses the lead to the first member who acts.
    // A newer invite replaces one waiting.
    GroupResult invite(const std::string& from, const std::string& to, double now);
    // Who's waiting for `name` to answer them ("" none, or it ran out).
    std::string invite_for(const std::string& name, double now) const;
    // The invite waiting for `name`, taken: they join the inviter's group
    // (a new one, if the inviter had none).
    GroupResult accept(const std::string& name, double now);
    GroupResult decline(const std::string& name);
    // Out of their group; a group left with one is no more; a leader's
    // going passes the lead to the longest-standing member.
    GroupResult leave(const std::string& name);
    GroupResult kick(const std::string& by, const std::string& who);
    GroupResult promote(const std::string& by, const std::string& who);
    std::optional<GroupView> group_of(const std::string& name) const;
    // Whose turn it is to loot, of `eligible` (members of `group` at a kill,
    // in any order): the next of the group's members in turn, after the
    // last one who had it. "" if none of them is in the group.
    std::string next_looter(uint32_t group, const std::vector<std::string>& eligible);

    // Where players are (a planet's name, a battle's), told by the servers
    // as they come and go; "" nowhere (offline, or between servers).
    void present(const std::string& name, const std::string& where);
    void absent(const std::string& name, const std::string& where);
    std::string where(const std::string& name) const;

    // Counts changes to groups, invites and whereabouts: a server rebuilds
    // its players' GroupSync when it moves.
    uint64_t revision() const {
        std::lock_guard lock(mutex_);
        return revision_;
    }

    // Friends and ignores (docs/SOCIAL.md), kept here for every server in
    // the process, as whereabouts are (a whisper from another planet is
    // checked against the lists of the one it's to): a server gives a
    // player's (from its store) as they arrive, unless they're here
    // already, and each change they make.
    bool has_social(const std::string& name) const;
    void set_social(const std::string& name, SocialLists lists);
    SocialLists social(const std::string& name) const;
    // Whether `who` ignores `whom`; whether `who` has `whom` as a friend
    // (names in any case).
    bool ignores(const std::string& who, const std::string& whom) const;
    bool befriends(const std::string& who, const std::string& whom) const;
    // Counts changes to anyone's lists and to whereabouts: a server
    // rebuilds its players' SocialSync when it moves.
    uint64_t social_revision() const {
        std::lock_guard lock(mutex_);
        return social_revision_;
    }

private:
    struct Group {
        uint32_t id = 0;
        std::string leader;
        std::vector<std::string> members;
        std::string last_looter;
    };
    struct Invite {
        std::string from;
        double until = 0;
    };
    Group* find_group(const std::string& name);
    const Group* find_group(const std::string& name) const;
    void remove_member(Group& group, const std::string& name);
    // A leader who's nowhere hands the lead to `by` (a member who's here).
    void claim_lead(Group& group, const std::string& by);

    mutable std::mutex mutex_;
    std::vector<Group> groups_;
    std::map<std::string, Invite> invites_;  // invitee -> invite
    std::map<std::string, std::string> where_;
    std::map<std::string, SocialLists> social_;
    uint32_t next_id_ = 1;
    uint64_t revision_ = 1;
    uint64_t social_revision_ = 1;
};

} // namespace swbfo::core
