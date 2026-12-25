#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace swbfo::core {

// What a chat line is: the channel everyone's on (the default), or one only
// some hear (those near, or one person).
enum class ChatKind : uint8_t {
    global,       // everyone's; `from` empty: the system's (who came online)
    say,          // said aloud: those within chat_say_range of `entity`
    yell,         // yelled (in capitals): those within chat_yell_range
    emote,        // `text` is the whole line ("Ahsoka bows to you."), `from` who did it
    whisper_in,   // `from` whispered it to you
    whisper_out,  // you whispered it to `from`
    notice,       // the system's, to you alone (a command's answer)
    group,        // to your group (/g), from `from`
};

// A line of the server's chat.
struct ChatLine {
    uint32_t id = 0;     // from 1, in order
    std::string from;    // the player; empty for the system's
    std::string text;
    ChatKind kind = ChatKind::global;
    // Said aloud (say, yell, emote): who said it, an entity of the server it
    // was said on (whose clients alone hear it): a bubble over their head.
    uint32_t entity = 0;

    friend bool operator==(const ChatLine&, const ChatLine&) = default;
};

inline constexpr size_t chat_max_length = 200;  // characters of a line a player says
inline constexpr size_t chat_kept = 256;         // lines the channel keeps
// Seconds a player who left one of the process's servers has to arrive at
// another (a starship to another planet, into a battle and back) before the
// channel says they went offline.
inline constexpr double chat_offline_grace = 20.0;
// Meters a line said aloud carries (Galaxies' spatial chat volumes,
// chat/spatial_chat_types.iff: said 50, yelled 100). Emotes carry as far as
// a line said.
inline constexpr double chat_say_range = 50.0;
inline constexpr double chat_yell_range = 100.0;

// What a whisper came to.
enum class WhisperResult : uint8_t { sent, empty, offline, self };

// The one channel every server in the process shares (the planets' and their
// battles'): what players say, and who came online and went offline. A
// player is online while on any of them; leaving one for another isn't
// going offline. Lines may be for some alone (said aloud near them, a
// whisper, a notice): each carries its audience, and a player is sent the
// lines that are everyone's or theirs. Its servers may be on threads of
// their own (a battle's is): each call is one at a time.
class ChatChannel {
public:
    // A player's line for everyone (cleaned: control characters out,
    // trimmed, cut to chat_max_length); its id, or 0 if nothing's left of it.
    uint32_t say(const std::string& from, const std::string& text);
    // A line said aloud (say, yell, emote) by `from` (entity `entity` on its
    // server), for `audience` alone (those near, by name: the speaker too,
    // if they're to read it); none: nothing posted. Cleaned as say's (an
    // emote's line may run longer: it has names in it); a yell in capitals.
    // Its id, or 0.
    uint32_t local(ChatKind kind, const std::string& from, uint32_t entity, const std::string& text,
                   std::vector<std::string> audience);
    // `from` whispers `text` to whoever's online by the name `to` (any
    // case): a line to each (whisper_out to them, whisper_in to the other),
    // and whom `/reply` answers is now `from`.
    WhisperResult whisper(const std::string& from, const std::string& to, const std::string& text);
    // Who whispered `name` last ("" no one).
    std::string reply_to(const std::string& name) const;
    // A line from the system to `to` alone (not cleaned; cut to 255 bytes).
    uint32_t notice(const std::string& to, const std::string& text);
    // `from` to their group, `members` (by name; them too). Cleaned as
    // say's. Its id, or 0.
    uint32_t group(const std::string& from, const std::string& text, std::vector<std::string> members);
    // A line from the system to everyone (a restart's warning; not cleaned;
    // cut to 255 bytes). Its id, or 0 if empty.
    uint32_t announce(const std::string& text);
    // On one of the servers now; says they came online if they weren't.
    void arrive(const std::string& name);
    // Off one of the servers (left, timed out, moved on) at `now`.
    void depart(const std::string& name, double now);
    // Says who went offline: off every server for chat_offline_grace.
    void update(double now);

    uint32_t latest() const {
        std::lock_guard lock(mutex_);
        return next_id_ - 1;
    }
    // The lines after `id` the channel still keeps, oldest first, at most
    // `most`: every one (whoever it's for).
    std::vector<ChatLine> since(uint32_t id, size_t most = chat_kept) const;
    // The same, of the lines `viewer` is sent (everyone's, and theirs),
    // but what those they ignore (`ignored`, names in any case: docs/SOCIAL.md)
    // say, yell, emote, whisper them or say to their group.
    std::vector<ChatLine> since_for(const std::string& viewer, uint32_t id, size_t most = chat_kept,
                                    const std::vector<std::string>& ignored = {}) const;
    bool online(const std::string& name) const;
    // Players on one of the servers now (in a battle too).
    size_t online_count() const {
        std::lock_guard lock(mutex_);
        return on_.size();
    }
    // The online player `name` is (any case): their name as written, or "".
    std::string online_name(const std::string& name) const;

private:
    struct Kept {
        ChatLine line;
        std::vector<std::string> audience;  // empty: everyone
    };
    uint32_t post(ChatLine line, std::vector<std::string> audience = {});

    mutable std::recursive_mutex mutex_;  // (some of its calls make others)
    std::deque<Kept> lines_;
    uint32_t next_id_ = 1;
    std::map<std::string, int> on_;           // name -> servers they're on
    std::map<std::string, double> leaving_;   // name -> when they left the last
    std::map<std::string, std::string> replies_;  // name -> who whispered them last
};

// What a line typed into the chat asks: plain text is said to everyone;
// a slash starts a command.
struct ChatCommand {
    enum class Kind : uint8_t {
        global,   // `text` to everyone (no slash)
        say,      // /say, /s
        yell,     // /yell, /y, /shout
        emote,    // /me, /em, /emote: `text` is what you do
        whisper,  // /whisper, /w, /tell, /t: `name` the one, `text` what
        reply,    // /reply, /r: `text` to whoever whispered you last
        help,     // /help [topic] (xp: how experience works), /?
        emotes,   // /emotes, /socials: `text` an optional start to list those of
        dance,    // /startdance, /changedance (/dance stays the emote): `text` the dance (core/performance.h), empty to list them
        song,     // /startmusic, /changemusic, /song: `text` the song's number, empty to list them
        place,    // /place: `text` a structure type and quarter turns (admins: docs/HOUSING.md)
        unplace,  // /unplace: the nearest structure taken away (admins)
        deed,     // /deed: `text` a structure type, whose deed is given (admins)
        decor,    // /decor: `text` a decor item (its id or the start of one), given (admins)
        battle,   // /citybattle: `text` a town (or none: at random), a city battle started there now (admins; docs/CITY_BATTLES.md)
        unstuck,  // /unstuck, /stuck: one wedged in the world moved to the nearest spot they walk on from (GameServer::unstuck_command)
        // The Galactic Senate (Game Masters; docs/HOUSING.md, H11): /appeals
        // lists those open, /appeals <id> reads one; /judge <id> just|<credits>.
        appeals,
        judge,
        // Groups (groups.h): /invite <name> (or whom you aim at), /join,
        // /decline, /leave, /kick <name>, /leader <name>; /g <text> to it.
        invite,
        join,
        decline,
        leave,
        kick,
        leader,
        group,
        // Friends and ignores (docs/SOCIAL.md): /friend <name> (/addfriend),
        // /unfriend <name> (/removefriend), /friends (/friendlist);
        // /ignore <name> (/addignore), /unignore <name> (/removeignore),
        // /ignores (/ignorelist). /friend or /ignore alone lists them too.
        friend_add,
        friend_remove,
        friends,
        ignore_add,
        ignore_remove,
        ignores,
        social,   // any other /word: `name` the word (lowercase), `text` whom at
    };
    Kind kind = Kind::global;
    std::string name;
    std::string text;
};

ChatCommand parse_chat_command(std::string_view line);

} // namespace swbfo::core
