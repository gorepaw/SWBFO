// The launcher's news: news.json's posts and their HTML as text blocks (no network).

#include <cstdio>
#include <stdexcept>
#include <string>

#include "news.h"

using namespace swbfo::launcher;

namespace {

int failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                \
        }                                                              \
    } while (0)

const std::string site = "https://swbfo.com";

std::string plain(const NewsBlock& b) {
    std::string s;
    for (const auto& r : b.runs) s += r.text;
    return s;
}

void test_blocks() {
    const auto blocks = html_blocks(
        "<p>A small update &amp; a fix.\n  Its first start takes a few minutes.</p>"
        "<h3>Changes</h3><ul><li><strong>Town walls.</strong> Shots stop at the walls &gt; before.</li>"
        "<li>See <a href=\"/game.html\">the game</a> and <a href='https://example.com/x'>this</a>, "
        "<a href=\"faq.html\">not this</a>.</li></ul><!-- a <p>comment</p> -->tail text",
        site);
    CHECK(blocks.size() == 5);
    if (blocks.size() != 5) return;
    CHECK(blocks[0].kind == NewsBlock::paragraph);
    CHECK(plain(blocks[0]) == "A small update & a fix. Its first start takes a few minutes.");
    CHECK(blocks[1].kind == NewsBlock::heading && plain(blocks[1]) == "Changes");
    CHECK(blocks[2].kind == NewsBlock::item);
    CHECK(blocks[2].runs.size() == 2);
    CHECK(blocks[2].runs[0].strong && blocks[2].runs[0].text == "Town walls. ");
    CHECK(!blocks[2].runs[1].strong && blocks[2].runs[1].text == "Shots stop at the walls > before.");
    CHECK(plain(blocks[3]) == "See the game and this, not this.");
    bool game = false, outside = false, relative = true;  // a relative link is plain text
    for (const auto& run : blocks[3].runs) {
        NewsRun r = run;  // a run may end in the space before the next
        while (!r.text.empty() && r.text.back() == ' ') r.text.pop_back();
        if (r.text == "the game") game = r.href == "https://swbfo.com/game.html";
        if (r.text == "this") outside = r.href == "https://example.com/x";
        if (r.text.find("not this") != std::string::npos) relative = relative && r.href.empty();
        if (r.href.find("faq") != std::string::npos) relative = false;
    }
    CHECK(game && outside && relative);
    CHECK(blocks[4].kind == NewsBlock::paragraph && plain(blocks[4]) == "tail text");
}

void test_entities() {
    const auto b = html_blocks("<p>&#8212; &#x2192; &hellip; &bogus; a&nbsp;b &lt;3</p>", site);
    CHECK(b.size() == 1);
    if (b.size() == 1) CHECK(plain(b[0]) == "\xE2\x80\x94 \xE2\x86\x92 \xE2\x80\xA6 &bogus; a b <3");
}

void test_anchor_and_date() {
    CHECK(news_anchor("2026-12-23", "Patch notes: 2026.12.23.2", "2026.12.23.2") == "v2026.12.23.2");
    CHECK(news_anchor("2026-12-16", "A bigger website and wiki!", "") == "2026-12-16-a-bigger-website-and-wiki");
    CHECK(news_anchor("2026-12-16", "  --Hi--  ", "") == "2026-12-16-hi");
    CHECK(news_date_text("2026-12-03") == "3 December 2026");
    CHECK(news_date_text("soon") == "soon");
}

void test_posts() {
    const auto posts = parse_news(
        R"([{"date":"2026-12-16","title":"Old","tag":"news","body_html":"<p>x</p>"},
            {"title":"no date"},
            {"date":"2026-12-23","title":"Patch notes: 1.2","tag":"patch","version":"1.2","body_html":""},
            5])",
        site);
    CHECK(posts.size() == 2);
    if (posts.size() != 2) return;
    CHECK(posts[0].title == "Patch notes: 1.2" && posts[0].tag == "patch");
    CHECK(posts[0].url == "https://swbfo.com/news.html#v1.2");
    CHECK(posts[1].url == "https://swbfo.com/news.html#2026-12-16-old");
    CHECK(posts[1].blocks.size() == 1);
    bool threw = false;
    try {
        parse_news("{\"not\":\"a list\"}", site);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

} // namespace

int main() {
    try {
        test_blocks();
        test_entities();
        test_anchor_and_date();
        test_posts();
    } catch (const std::exception& e) {
        std::printf("FAIL: exception: %s\n", e.what());
        ++failures;
    }
    if (failures == 0) {
        std::printf("news_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
