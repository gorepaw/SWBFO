// News: posts from /news.json, newest first. The news page lists them with
// All / News / Patches filters; the front page shows the latest as a strip.
// Each post: { date: "YYYY-MM-DD", title, tag: "news" | "patch", body_html }.
// body_html is written by the site's owner in news.json (never user input).
// Each post has an anchor (news.html#v2026.12.23.2), which the launcher links to.
const feed = document.getElementById("news-feed");
const strip = document.getElementById("news-strip");

const fmt = new Intl.DateTimeFormat("en-GB", { day: "numeric", month: "long", year: "numeric", timeZone: "UTC" });
const dateText = (d) => {
  const when = new Date(`${d}T00:00:00Z`);
  return Number.isNaN(when.getTime()) ? d : fmt.format(when);
};
// A post's anchor: "v<version>" for patch notes, else "<date>-<title slug>".
// The launcher builds the same (launcher/news.cpp, news_anchor): keep them in step.
const anchor = (p) =>
  p.version
    ? `v${p.version}`
    : `${p.date}-${String(p.title).toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "")}`.replace(/-+$/, "");
const el = (tag, className, text) => {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined) node.textContent = text;
  return node;
};

async function load() {
  const res = await fetch("/news.json", { cache: "no-cache" });
  if (!res.ok) throw new Error(String(res.status));
  const posts = await res.json();
  if (!Array.isArray(posts)) throw new Error("news.json is not a list");
  return posts
    .filter((p) => p && p.date && p.title)
    .sort((a, b) => (a.date < b.date ? 1 : a.date > b.date ? -1 : 0));
}

function renderStrip(posts) {
  const latest = posts[0];
  if (!strip || !latest) return;
  const link = el("a", "strip");
  link.href = `/news.html#${anchor(latest)}`;
  link.append(
    el("span", "news-tag" + (latest.tag === "patch" ? " patch" : ""), latest.tag === "patch" ? "Patch" : "News"),
    el("span", "strip-date", dateText(latest.date)),
    el("span", "strip-title", latest.title),
    el("span", "strip-more", "All news"),
  );
  strip.replaceChildren(link);
  strip.hidden = false;
}

function renderFeed(posts) {
  if (!feed) return;
  const buttons = [...document.querySelectorAll("[data-filter]")];
  const draw = (filter) => {
    for (const b of buttons) b.setAttribute("aria-pressed", String(b.dataset.filter === filter));
    const shown = posts.filter((p) => filter === "all" || p.tag === filter);
    if (!shown.length) {
      feed.replaceChildren(el("p", "news-empty", "Nothing here yet."));
      return;
    }
    feed.replaceChildren(
      ...shown.map((p) => {
        const post = el("article", "panel news-post");
        post.id = anchor(p);
        const meta = el("p", "news-meta");
        const time = el("time", "", dateText(p.date));
        time.dateTime = p.date;
        meta.append(el("span", "news-tag" + (p.tag === "patch" ? " patch" : ""), p.tag === "patch" ? "Patch" : "News"), time);
        const body = el("div", "news-body");
        body.innerHTML = p.body_html || "";
        post.append(meta, el("h2", "", p.title), body);
        return post;
      }),
    );
  };
  for (const b of buttons) b.addEventListener("click", () => draw(b.dataset.filter));
  draw("all");
  // The posts arrive after the page, so the browser can't jump to #<anchor> by itself.
  const target = location.hash && document.getElementById(decodeURIComponent(location.hash.slice(1)));
  if (target) target.scrollIntoView();
}

if (feed || strip) {
  load().then(
    (posts) => {
      renderStrip(posts);
      renderFeed(posts);
    },
    () => {
      if (feed) feed.replaceChildren(el("p", "news-empty", "News couldn't be loaded. Try again later."));
    },
  );
}
