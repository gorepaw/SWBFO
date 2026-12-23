#include <algorithm>
#include <string>
#include <vector>

#include "swbfo/core/chat.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/performance.h"
#include "swbfo/core/server.h"
#include "swbfo/core/socials.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::core::net::LoopbackHub;
using swbfo::core::net::LoopbackLink;

namespace {

std::vector<std::string> texts(const std::vector<ChatLine>& lines) {
    std::vector<std::string> out;
    for (const ChatLine& line : lines) out.push_back(line.from.empty() ? "* " + line.text : line.from + ": " + line.text);
    return out;
}

// The channel alone: lines cleaned and numbered; online once (on two
// servers at once, or back within the grace), offline after it.
void test_channel() {
    ChatChannel chat;
    chat.arrive("Lando");
    CHECK(texts(chat.since(0)) == std::vector<std::string>{"* Lando has come online."});
    CHECK(chat.say("Lando", "  hello\n  there   ") == 2);
    CHECK(chat.since(1).size() == 1 && chat.since(1)[0].text == "hello there");
    CHECK(chat.say("Lando", " \t ") == 0 && chat.say("", "hi") == 0);  // nothing to say, or no one saying it
    CHECK(chat.say("Lando", std::string(500, 'a')) != 0 && chat.since(2)[0].text.size() == chat_max_length);
    const uint32_t before = chat.latest();
    chat.arrive("Lando");  // a second server (a planet, a battle)
    chat.depart("Lando", 0);
    chat.update(100);
    CHECK(chat.latest() == before && chat.online("Lando"));  // still on the other
    chat.depart("Lando", 100);  // off both: leaving...
    chat.update(105);
    chat.arrive("Lando");  // ...and back within the grace (a starship's hop)
    chat.update(200);
    CHECK(chat.latest() == before);
    chat.depart("Lando", 200);
    chat.update(200 + chat_offline_grace - 1);
    CHECK(chat.latest() == before && chat.online("Lando"));
    chat.update(200 + chat_offline_grace);
    CHECK(chat.since(before).size() == 1 && chat.since(before)[0].text == "Lando has gone offline." &&
          !chat.online("Lando"));
    // The system's line to everyone (a restart's warning).
    chat.arrive("Kyle");
    CHECK(chat.online_count() == 1);
    const uint32_t warned = chat.announce("Server restarting in 10 seconds.");
    CHECK(warned == chat.latest() && chat.announce("") == 0);
    CHECK(texts(chat.since_for("Kyle", warned - 1)) == std::vector<std::string>{"* Server restarting in 10 seconds."});
    for (int i = 0; i < int(chat_kept) + 40; ++i) chat.say("Kyle", "spam");
    CHECK(chat.since(0).size() == chat_kept && chat.since(0, 5).size() == 5 &&
          chat.since(0, 5).back().id == chat.latest());
}

// Through a server: two players see each other come online and what each
// says; one saying too much at once is slowed; leaving, offline.
void test_through_a_server() {
    const Heightfield ground(33, 4.0, -64.0, -64.0, std::vector<float>(33 * 33, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    LoopbackLink b_link(hub, {3, 1});
    ServerConfig config;
    GameServer server(server_link, world, config);
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Ahsoka"});
    GameClient b(b_link, world, ClientConfig{.server = {1, 1}, .name = "Bossk"});
    std::vector<std::string> seen_a, seen_b;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            b.update(now);
            server.update(now);
            for (const std::string& t : texts(a.take_chat())) seen_a.push_back(t);
            for (const std::string& t : texts(b.take_chat())) seen_b.push_back(t);
        }
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
    CHECK(std::count(seen_b.begin(), seen_b.end(), "* Ahsoka has come online.") == 1);
    CHECK(std::count(seen_b.begin(), seen_b.end(), "* Bossk has come online.") == 1);
    a.send_chat("Hello there");
    run(0.5);
    CHECK(std::count(seen_b.begin(), seen_b.end(), "Ahsoka: Hello there") == 1);
    CHECK(std::count(seen_a.begin(), seen_a.end(), "Ahsoka: Hello there") == 1);  // their own too
    // Ten at once: the first chat_burst, then slowed.
    for (int i = 0; i < 10; ++i) b.send_chat("line " + std::to_string(i));
    run(0.5);
    const auto said = std::count_if(seen_a.begin(), seen_a.end(), [](const std::string& t) {
        return t.starts_with("Bossk: line");
    });
    CHECK(said == long(chat_burst));
    run(chat_refill * 2);
    b.send_chat("later");
    run(0.5);
    CHECK(std::count(seen_a.begin(), seen_a.end(), "Bossk: later") == 1);
    // Bossk leaves: offline once the grace is up.
    b.disconnect();
    run(chat_offline_grace + 1.0);
    CHECK(std::count(seen_a.begin(), seen_a.end(), "* Bossk has gone offline.") == 1);
}

// Bots aren't on the chat: on a hosted server (no accounts), a bot with the
// server's bot ticket (a city battle's) doesn't come online on it.
void test_bots_off_the_chat() {
    const Heightfield ground(33, 4.0, -64.0, -64.0, std::vector<float>(33 * 33, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    LoopbackLink bot_link(hub, {3, 1});
    ServerConfig config;
    GameServer server(server_link, world, config);
    server.bot_ticket = 77;
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Ahsoka"});
    GameClient bot(bot_link, world, ClientConfig{.server = {1, 1}, .name = "TK-4966", .ticket = 77});
    std::vector<std::string> seen;
    for (double now = 0; now < 1.0; now += 1.0 / 30.0) {
        a.update(now);
        bot.update(now);
        server.update(now);
        for (const std::string& t : texts(a.take_chat())) seen.push_back(t);
    }
    CHECK(a.status() == GameClient::Status::connected && bot.status() == GameClient::Status::connected);
    CHECK(std::count(seen.begin(), seen.end(), "* Ahsoka has come online.") == 1);
    CHECK(std::count(seen.begin(), seen.end(), "* TK-4966 has come online.") == 0);
}

// Lines for some alone: said aloud to those near (a yell in capitals), a
// whisper (to the one, any case; a line each), a notice. Each reads only
// everyone's and their own.
void test_audiences() {
    ChatChannel chat;
    chat.arrive("Han");
    chat.arrive("Leia");
    chat.arrive("Chewie");
    const uint32_t start = chat.latest();
    CHECK(chat.local(ChatKind::say, "Han", 7, "hello", {"Han", "Leia"}) != 0);
    CHECK(chat.local(ChatKind::yell, "Han", 7, "look out!", {"Han", "Leia", "Chewie"}) != 0);
    CHECK(chat.local(ChatKind::say, "Han", 7, "anyone?", {}) == 0);  // no one near: not even everyone
    CHECK(chat.since_for("Chewie", start).size() == 1 && chat.since_for("Chewie", start)[0].text == "LOOK OUT!" &&
          chat.since_for("Chewie", start)[0].kind == ChatKind::yell && chat.since_for("Chewie", start)[0].entity == 7);
    CHECK(chat.since_for("Leia", start).size() == 2 && chat.since_for("Leia", start)[0].kind == ChatKind::say);
    const uint32_t before = chat.latest();
    CHECK(chat.whisper("Han", "leia", "  I know  ") == WhisperResult::sent);
    CHECK(chat.whisper("Han", "Lando", "hi") == WhisperResult::offline);
    CHECK(chat.whisper("Han", "HAN", "hi") == WhisperResult::self);
    CHECK(chat.whisper("Han", "Leia", " ") == WhisperResult::empty);
    const auto han = chat.since_for("Han", before);
    const auto leia = chat.since_for("Leia", before);
    CHECK(han.size() == 1 && han[0].kind == ChatKind::whisper_out && han[0].from == "Leia" && han[0].text == "I know");
    CHECK(leia.size() == 1 && leia[0].kind == ChatKind::whisper_in && leia[0].from == "Han");
    CHECK(chat.since_for("Chewie", before).empty());
    CHECK(chat.reply_to("Leia") == "Han" && chat.reply_to("Han").empty());
    CHECK(chat.online_name("CHEWIE") == "Chewie" && chat.online_name("Lando").empty());
    chat.notice("Chewie", "Roar.");
    CHECK(chat.since_for("Chewie", before).size() == 1 && chat.since_for("Chewie", before)[0].kind == ChatKind::notice &&
          chat.since_for("Han", before).size() == 1);
    // Everyone's lines still reach everyone.
    chat.say("Leia", "Everyone, to the ship");
    CHECK(chat.since_for("Chewie", before).size() == 2);
    // Gone offline: a /reply finds them gone.
    chat.depart("Han", 0);
    chat.update(chat_offline_grace);
    CHECK(chat.reply_to("Leia") == "Han" && chat.whisper("Leia", "Han", "wait") == WhisperResult::offline);
}

void test_commands() {
    using K = ChatCommand::Kind;
    const auto is = [](const ChatCommand& c, K kind, const std::string& name, const std::string& text) {
        return c.kind == kind && c.name == name && c.text == text;
    };
    CHECK(is(parse_chat_command("  hello there "), K::global, "", "hello there"));
    CHECK(is(parse_chat_command("/say hi all"), K::say, "", "hi all"));
    CHECK(is(parse_chat_command("/S hi"), K::say, "", "hi"));
    CHECK(is(parse_chat_command("/yell run"), K::yell, "", "run"));
    CHECK(is(parse_chat_command("/shout run"), K::yell, "", "run"));
    CHECK(is(parse_chat_command("/w Leia  meet me  "), K::whisper, "Leia", "meet me"));
    CHECK(is(parse_chat_command("/tell Leia"), K::whisper, "Leia", ""));
    CHECK(is(parse_chat_command("/r on my way"), K::reply, "", "on my way"));
    CHECK(is(parse_chat_command("/reply ok"), K::reply, "", "ok"));
    CHECK(is(parse_chat_command("/me waves"), K::emote, "", "waves"));
    CHECK(is(parse_chat_command("/help"), K::help, "", ""));
    CHECK(is(parse_chat_command("/help XP"), K::help, "", "XP"));
    CHECK(is(parse_chat_command("/emotes b"), K::emotes, "", "b"));
    CHECK(is(parse_chat_command("/Bow Leia"), K::social, "bow", "Leia"));
    CHECK(is(parse_chat_command("/cheer"), K::social, "cheer", ""));
    // What an Entertainer performs (/dance stays Galaxies' emote).
    CHECK(is(parse_chat_command("/startdance Tatooine Jazz"), K::dance, "", "Tatooine Jazz"));
    CHECK(is(parse_chat_command("/changedance"), K::dance, "", ""));
    CHECK(is(parse_chat_command("/startmusic 4"), K::song, "", "4"));
    CHECK(is(parse_chat_command("/song 12"), K::song, "", "12"));
    CHECK(is(parse_chat_command("/dance"), K::social, "dance", ""));
    CHECK(find_dance("tatooine jazz") == "tatooine" && find_dance("BREAKDANCE") == "breakdance" &&
          find_dance("pei yi") == "pei_yi" && !find_dance("moonwalk"));
    CHECK(find_song("1") == "song01" && find_song("13") == "song19" && !find_song("0") && !find_song("14") &&
          !find_song("x"));
    CHECK(song_number("song16") == 12 && song_number("song11") == 0);
}

// Socials' lines, the export's columns: name, three animations, then alone
// (you, others), self (you, others), target (you, others, them).
const char* socials_tsv =
    "# name\tanimations...\n"
    "bow\tbow1\tbow3\tbow2\tYou bow.\t%TU bows.\tYou bow to yourself.\t%TU bows to %OUself.\t"
    "You bow to %TT.\t%TU bows to %TT.\t%TU bows to you.\n"
    "point\t\t\t\t\t\t\t\tYou point at %TT.\t%TU points %PU finger at %TT.\t%TU points at you.\n"
    "nod\t\t\t\tYou nod.\t%TU nods, %SU agrees.\t\t\t\t\t\n";

void test_socials() {
    const Socials socials = Socials::parse(socials_tsv);
    CHECK(socials.size() == 3 && socials.find("bow") != nullptr && socials.find("wave") == nullptr);
    CHECK(socials.names() == std::vector<std::string>({"bow", "nod", "point"}));
    const Social& bow = *socials.find("bow");
    CHECK(bow.animations[0] == "bow1" && bow.animations[2] == "bow2");
    const SocialPerson rey{"Rey", SocialPerson::Pronouns::she};
    const SocialPerson finn{"Finn", SocialPerson::Pronouns::he};
    const SocialPerson bantha{"bantha", SocialPerson::Pronouns::it};
    SocialLines l = social_lines(bow, rey, nullptr);
    CHECK(l.you == "You bow." && l.others == "Rey bows." && l.them.empty());
    l = social_lines(bow, rey, &rey);
    CHECK(l.you == "You bow to yourself." && l.others == "Rey bows to herself.");
    l = social_lines(bow, rey, &finn);
    CHECK(l.you == "You bow to Finn." && l.others == "Rey bows to Finn." && l.them == "Rey bows to you.");
    l = social_lines(*socials.find("point"), finn, &bantha);
    CHECK(l.others == "Finn points his finger at bantha.");
    CHECK(social_lines(*socials.find("point"), finn, nullptr).you.empty());  // needs someone
    CHECK(social_lines(*socials.find("nod"), rey, &finn).you.empty());       // done to no one
    CHECK(social_lines(*socials.find("nod"), rey, nullptr).others == "Rey nods, she agrees.");
    CHECK(Socials::load("no/such/file.tsv").empty());
}

// Through a server, three players: two side by side, one 70 m off. Said:
// heard near (and over the speaker: its entity); yelled: as far as the
// third; whispered: the one alone, who replies; an emote at whom one aims;
// commands answered with notices.
void test_spatial_through_a_server() {
    const Heightfield ground(65, 4.0, -128.0, -128.0, std::vector<float>(65 * 65, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    LoopbackLink b_link(hub, {3, 1});
    LoopbackLink c_link(hub, {4, 1});
    ServerConfig config;
    config.socials = std::make_shared<const Socials>(Socials::parse(socials_tsv));
    GameServer server(server_link, world, config);
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Ahsoka"});
    GameClient b(b_link, world, ClientConfig{.server = {1, 1}, .name = "Bossk"});
    GameClient c(c_link, world, ClientConfig{.server = {1, 1}, .name = "Cad"});
    std::vector<ChatLine> seen_a, seen_b, seen_c;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            b.update(now);
            c.update(now);
            server.update(now);
            for (ChatLine& l : a.take_chat()) seen_a.push_back(std::move(l));
            for (ChatLine& l : b.take_chat()) seen_b.push_back(std::move(l));
            for (ChatLine& l : c.take_chat()) seen_c.push_back(std::move(l));
        }
    };
    const auto has = [](const std::vector<ChatLine>& seen, ChatKind kind, const std::string& text) {
        return std::count_if(seen.begin(), seen.end(), [&](const ChatLine& l) {
            return l.kind == kind && l.text == text;
        });
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && c.status() == GameClient::Status::connected);
    const auto place = [&](const GameClient& who, double x) {
        MoveState state = *server.state_of(who.entity_id());
        state.position = {x, 0, 0};
        state.velocity = {};
        server.set_state(who.entity_id(), state);
    };
    place(a, 0);
    place(b, 3);
    place(c, 70);
    run(0.2);
    a.send_chat("/say Hello there");
    run(0.5);
    CHECK(has(seen_a, ChatKind::say, "Hello there") == 1 && has(seen_b, ChatKind::say, "Hello there") == 1);
    CHECK(has(seen_c, ChatKind::say, "Hello there") == 0);
    const auto said = std::find_if(seen_b.begin(), seen_b.end(), [](const ChatLine& l) { return l.kind == ChatKind::say; });
    CHECK(said != seen_b.end() && said->from == "Ahsoka" && said->entity == a.entity_id());
    a.send_chat("/y Come here");
    run(0.5);
    CHECK(has(seen_c, ChatKind::yell, "COME HERE") == 1);
    a.send_chat("plain is for everyone");
    run(0.5);
    CHECK(has(seen_c, ChatKind::global, "plain is for everyone") == 1);
    run(chat_refill * 4);  // (the allowance back)
    c.send_chat("/w ahsoka psst");
    run(0.5);
    CHECK(has(seen_a, ChatKind::whisper_in, "psst") == 1 && has(seen_c, ChatKind::whisper_out, "psst") == 1 &&
          has(seen_b, ChatKind::whisper_in, "psst") == 0);
    a.send_chat("/r what?");
    run(0.5);
    const auto reply = std::find_if(seen_c.begin(), seen_c.end(), [](const ChatLine& l) {
        return l.kind == ChatKind::whisper_in && l.text == "what?";
    });
    CHECK(reply != seen_c.end() && reply->from == "Ahsoka");
    run(chat_refill * 4);
    a.send_chat("/bow", b.entity_id());  // aimed at Bossk
    run(0.5);
    CHECK(has(seen_a, ChatKind::emote, "You bow to Bossk.") == 1);
    CHECK(has(seen_b, ChatKind::emote, "Ahsoka bows to you.") == 1);
    // Seen done, too: its Galaxies animation (the target case's), at Bossk.
    const auto& actions = b.field().actions;
    const auto bowing = std::find_if(actions.begin(), actions.end(), [&](const net::FieldAction& x) {
        return x.entity == a.entity_id();
    });
    CHECK(bowing != actions.end() && bowing->action == "emote:bow2" && bowing->target == b.entity_id());
    b.send_chat("/bow cad");  // named, but 67 m off
    b.send_chat("/bow");
    run(0.5);
    CHECK(has(seen_b, ChatKind::notice, "No one called \"cad\" is near enough.") == 1);
    CHECK(has(seen_a, ChatKind::emote, "Bossk bows.") == 1 && has(seen_c, ChatKind::emote, "Bossk bows.") == 0);
    run(chat_refill * 4);
    b.send_chat("/me grins");
    b.send_chat("/point");
    b.send_chat("/dance");
    run(0.5);
    CHECK(has(seen_a, ChatKind::emote, "Bossk grins") == 1);
    CHECK(has(seen_b, ChatKind::notice, "/point needs someone: aim at them, or /point <name>.") == 1);
    CHECK(has(seen_b, ChatKind::notice, "No command or emote /dance. /help lists the commands.") == 1);
    // An Entertainer's choices (core/performance.h): kept for their performances.
    b.send_chat("/startdance tumble");
    b.send_chat("/startmusic 3");
    b.send_chat("/startdance moonwalk");
    b.send_chat("/startmusic 99");
    run(0.5);
    CHECK(has(seen_b, ChatKind::notice, "You'll dance the Tumble when you perform.") == 1);
    CHECK(has(seen_b, ChatKind::notice, "You'll play song 3 when you perform.") == 1);
    CHECK(has(seen_b, ChatKind::notice, "No dance \"moonwalk\". /startdance lists them.") == 1);
    CHECK(has(seen_b, ChatKind::notice, "Songs are numbered 1 to 13.") == 1);
    const SpecialistState* chooser = server.specialist_state(b.entity_id());
    CHECK(chooser && chooser->dance_choice == "tumble" && chooser->song_choice == "song03");
    c.send_chat("/emotes");
    run(0.5);
    CHECK(has(seen_c, ChatKind::notice, "/bow, /nod, /point") == 1 && has(seen_a, ChatKind::notice, "/bow, /nod, /point") == 0);
}

} // namespace

int main() {
    test_channel();
    test_through_a_server();
    test_bots_off_the_chat();
    test_audiences();
    test_commands();
    test_socials();
    test_spatial_through_a_server();
    return swbfo::test::finish("chat_test");
}
