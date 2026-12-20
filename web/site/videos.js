// Videos: YouTube playlists and videos from /videos.json, newest first.
// Each entry has either `playlist` (YouTube playlist ID or URL, plus optional `thumbId`
// for the preview thumbnail) or `id` (YouTube video ID or URL), along with:
//   { date: "YYYY-MM-DD", title, category: "letsplay" | "walkthrough" | "devlog", description }.
// Nothing from YouTube is loaded until the visitor clicks play (privacy-enhanced embed).
(() => {
  "use strict";
  const feed = document.getElementById("videos-feed");
  const home = document.getElementById("videos-home");

  const CATEGORIES = {
    letsplay: { label: "Let's Play", cls: "letsplay" },
    walkthrough: { label: "Walkthrough", cls: "walkthrough" },
    devlog: { label: "Devlog", cls: "devlog" },
  };

  const fmt = new Intl.DateTimeFormat("en-GB", { day: "numeric", month: "long", year: "numeric", timeZone: "UTC" });
  const dateText = (d) => {
    const when = new Date(`${d}T00:00:00Z`);
    return Number.isNaN(when.getTime()) ? d : fmt.format(when);
  };

  const el = (tag, className, text) => {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined) node.textContent = text;
    return node;
  };

  function extractVideoId(raw) {
    if (!raw || typeof raw !== "string") return "";
    const s = raw.trim();
    if (/^[A-Za-z0-9_-]{11}$/.test(s)) return s;
    try {
      const u = new URL(s);
      if (u.hostname === "youtu.be") return u.pathname.slice(1).split("/")[0];
      if (u.searchParams.get("v")) return u.searchParams.get("v");
      const m = u.pathname.match(/\/(?:embed|shorts|live)\/([A-Za-z0-9_-]{11})/);
      if (m) return m[1];
    } catch {
      return "";
    }
    return "";
  }

  function extractPlaylistId(raw) {
    if (!raw || typeof raw !== "string") return "";
    const s = raw.trim();
    if (/^[A-Za-z0-9_-]{10,}$/.test(s) && !s.includes("/")) return s;
    try {
      const u = new URL(s);
      return (u.searchParams.get("list") || "").trim();
    } catch {
      return "";
    }
  }

  function buildPlayer({ embedSrc, thumbId, customThumb, title }) {
    const wrap = el("div", "video-frame");
    const btn = el("button", "video-facade");
    btn.type = "button";
    btn.setAttribute("aria-label", `Play ${title} (loads YouTube)`);

    const imgSrc = customThumb || (thumbId ? `https://i.ytimg.com/vi/${thumbId}/maxresdefault.jpg` : "");
    if (imgSrc) {
      const img = document.createElement("img");
      img.src = imgSrc;
      img.alt = title;
      img.loading = "lazy";
      img.width = 1280;
      img.height = 720;
      img.addEventListener("load", () => {
        // YouTube returns a 120x90 grey placeholder when maxresdefault isn't generated yet.
        if (!customThumb && thumbId && img.naturalWidth <= 120 && !img.dataset.fallback) {
          img.dataset.fallback = "1";
          img.src = `https://i.ytimg.com/vi/${thumbId}/hqdefault.jpg`;
        }
      });
      img.addEventListener("error", () => {
        if (!customThumb && thumbId && !img.dataset.fallback) {
          img.dataset.fallback = "1";
          img.src = `https://i.ytimg.com/vi/${thumbId}/hqdefault.jpg`;
        } else {
          img.hidden = true;
        }
      });
      btn.append(img);
    }

    const play = el("span", "video-play");
    play.setAttribute("aria-hidden", "true");
    play.innerHTML = '<svg viewBox="0 0 24 24" fill="currentColor"><path d="M8 5.14v13.72L19 12 8 5.14z"/></svg>';

    btn.append(play);
    btn.addEventListener("click", () => {
      const iframe = document.createElement("iframe");
      iframe.src = embedSrc;
      iframe.title = title;
      iframe.allow = "accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture; web-share";
      iframe.referrerPolicy = "strict-origin-when-cross-origin";
      iframe.allowFullscreen = true;
      wrap.replaceChildren(iframe);
    });

    wrap.append(btn);
    return wrap;
  }

  function resolveEntry(v) {
    const playlistId = extractPlaylistId(v.playlist);
    const videoId = extractVideoId(v.id);
    if (playlistId) {
      const thumbId = extractVideoId(v.thumbId) || videoId;
      return {
        isPlaylist: true,
        embedSrc: `https://www.youtube-nocookie.com/embed/videoseries?list=${encodeURIComponent(playlistId)}&autoplay=1&rel=0`,
        watchUrl: `https://www.youtube.com/playlist?list=${encodeURIComponent(playlistId)}`,
        watchLabel: "Watch playlist on YouTube",
        thumbId,
      };
    }
    if (videoId) {
      return {
        isPlaylist: false,
        embedSrc: `https://www.youtube-nocookie.com/embed/${encodeURIComponent(videoId)}?autoplay=1&rel=0`,
        watchUrl: `https://youtu.be/${encodeURIComponent(videoId)}`,
        watchLabel: "Watch on YouTube",
        thumbId: videoId,
      };
    }
    return null;
  }

  function buildCard(v, headingTag = "h2", extraClass = "") {
    const ref = resolveEntry(v);
    const cat = CATEGORIES[v.category] || { label: "Video", cls: "walkthrough" };
    const card = el("article", `panel video-card${extraClass ? " " + extraClass : ""}`);

    const player = buildPlayer({
      embedSrc: ref.embedSrc,
      thumbId: ref.thumbId,
      customThumb: v.thumbnail,
      title: v.title,
    });
    const info = el("div", "video-info");

    const meta = el("p", "news-meta");
    meta.append(el("span", `news-tag video-tag ${cat.cls}`, cat.label));
    if (ref.isPlaylist) {
      meta.append(el("span", "video-kind", "Playlist"));
    } else if (v.date) {
      const time = el("time", "", dateText(v.date));
      time.dateTime = v.date;
      meta.append(time);
    }

    info.append(meta, el(headingTag, "", v.title));
    if (v.description) info.append(el("p", "video-desc", v.description));

    const links = el("p", "video-links");
    const yt = el("a", "", ref.watchLabel);
    yt.href = ref.watchUrl;
    yt.target = "_blank";
    yt.rel = "noopener";
    links.append(yt);
    info.append(links);

    card.append(player, info);
    return card;
  }

  async function load() {
    const res = await fetch("/videos.json", { cache: "no-cache" });
    if (!res.ok) throw new Error(String(res.status));
    const list = await res.json();
    if (!Array.isArray(list)) throw new Error("videos.json is not a list");
    return list
      .filter((v) => v && resolveEntry(v) && v.title)
      .sort((a, b) => ((a.date || "") < (b.date || "") ? 1 : (a.date || "") > (b.date || "") ? -1 : 0));
  }

  function renderHome(videos) {
    if (!home || !videos.length) return;
    const shown = videos.slice(0, 3);
    if (shown.length === 1) {
      home.className = "videos-home single";
      home.replaceChildren(buildCard(shown[0], "h3", "featured"));
    } else {
      home.className = "videos-home grid" + (shown.length === 2 ? " two" : " three");
      home.replaceChildren(...shown.map((v) => buildCard(v, "h3")));
    }
    const section = home.closest("section");
    if (section) {
      section.hidden = false;
      if (location.hash === "#videos") section.scrollIntoView();
    }
  }

  function renderFeed(videos) {
    if (!feed) return;
    const buttons = [...document.querySelectorAll("[data-vfilter]")];
    const draw = (filter) => {
      for (const b of buttons) b.setAttribute("aria-pressed", String(b.dataset.vfilter === filter));
      const shown = videos.filter((v) => filter === "all" || v.category === filter);
      if (!shown.length) {
        feed.className = "videos-feed";
        feed.replaceChildren(el("p", "news-empty", "Nothing in this category yet."));
        return;
      }
      feed.className = shown.length === 1 ? "videos-feed single" : "videos-feed multi";
      feed.replaceChildren(...shown.map((v) => buildCard(v, "h2")));
    };
    for (const b of buttons) b.addEventListener("click", () => draw(b.dataset.vfilter));
    draw("all");
  }

  if (feed || home) {
    load().then(
      (videos) => {
        renderHome(videos);
        renderFeed(videos);
      },
      () => {
        if (feed) feed.replaceChildren(el("p", "news-empty", "Videos couldn't be loaded. Try again later."));
      },
    );
  }
})();
