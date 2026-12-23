#pragma once

#include <string>
#include <vector>

namespace swbfo::launcher {

// The website's news (web/site/news.json, docs/DISTRIBUTION.md's launcher
// section): patch notes and other posts, shown on the launcher's ready screen
// with links to each post on the site.

// A piece of a block's text: plain, bold (<strong>/<b>/<code>) or a link.
struct NewsRun {
    std::string text;
    bool strong = false;
    std::string href;  // absolute (the site's base prepended to "/..."), empty: not a link
};

struct NewsBlock {
    enum Kind { paragraph, heading, item };
    Kind kind = paragraph;
    std::vector<NewsRun> runs;
};

struct NewsPost {
    std::string date;     // YYYY-MM-DD
    std::string title;
    std::string tag;      // "news" or "patch"
    std::string version;  // patch notes: the release
    std::string url;      // the post on the site: <site>/news.html#<anchor>
    std::vector<NewsBlock> blocks;
};

// news.json's posts, newest first; posts without a date or title are skipped.
// Throws std::runtime_error when the text isn't a JSON list.
std::vector<NewsPost> parse_news(const std::string& json_text, const std::string& site);

// body_html (written by the site's owner, never user input) as blocks: <p>,
// <h1>-<h6> and <li> start blocks, text outside them is a paragraph, other tags
// only style the text. Entities are decoded and whitespace collapsed.
std::vector<NewsBlock> html_blocks(const std::string& html, const std::string& site);

// A post's anchor on news.html, as web/site/news.js gives it: "v<version>" for
// patch notes, else "<date>-<title, lowercase, other characters as dashes>".
std::string news_anchor(const std::string& date, const std::string& title, const std::string& version);

// "2026-12-23" -> "23 December 2026" (as the site shows it); other text as it is.
std::string news_date_text(const std::string& date);

} // namespace swbfo::launcher
