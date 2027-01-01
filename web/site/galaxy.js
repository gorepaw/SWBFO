// The galaxy page (galaxy.html), the leaderboards (leaderboards.html) and a character's page (character.html): public numbers from the
// game server, through /api/public. Plain JavaScript; every name is set as text, never as markup.
(() => {
  const API = "/api/public";
  const SIDES = { rebellion: "Rebellion", empire: "Galactic Empire", republic: "Republic", separatists: "Separatists", none: "Neutral" };
  const ORDER = ["rebellion", "empire", "republic", "separatists", "none"];
  const NOT_AVAILABLE = "The galaxy's data isn't available right now. Try again in a few minutes.";

  const $ = (id) => document.getElementById(id);
  const number = (n) => Number(n || 0).toLocaleString("en-US");
  const sideName = (key) => SIDES[key] || SIDES.none;
  const sideClass = (key) => `f-${SIDES[key] ? key : "none"}`;

  function el(tag, props = {}, ...children) {
    const node = document.createElement(tag);
    for (const [key, value] of Object.entries(props)) {
      if (value === false || value === null || value === undefined) continue;
      if (key === "class") node.className = value;
      else if (key === "text") node.textContent = value;
      else node.setAttribute(key, value === true ? "" : value);
    }
    for (const child of children.flat(Infinity)) {
      if (child === null || child === undefined || child === false) continue;
      node.append(child);
    }
    return node;
  }

  function show(container, ...children) {
    container.replaceChildren(...children.flat(Infinity).filter(Boolean));
  }

  function unavailable(container, text = NOT_AVAILABLE) {
    show(container, el("div", { class: "unavailable", role: "status" }, el("p", { text })));
  }

  async function load(path) {
    const response = await fetch(API + path, { headers: { Accept: "application/json" } });
    if (!response.ok) {
      const error = new Error(`HTTP ${response.status}`);
      error.status = response.status;
      throw error;
    }
    return response.json();
  }

  function ago(seconds) {
    if (seconds === null || seconds === undefined) return "";
    if (seconds < 90) return "just now";
    if (seconds < 5400) return `${Math.round(seconds / 60)} minutes ago`;
    if (seconds < 172800) return `${Math.round(seconds / 3600)} hours ago`;
    return `${Math.round(seconds / 86400)} days ago`;
  }

  function duration(seconds) {
    const d = Math.floor(seconds / 86400), h = Math.floor((seconds % 86400) / 3600), m = Math.floor((seconds % 3600) / 60);
    return d ? `${d} d ${h} h` : h ? `${h} h ${m} min` : `${m} min`;
  }

  const titleCase = (text) => String(text || "").replace(/(^|[\s_-])(\w)/g, (_, space, c) => (space === "_" || space === "-" ? " " : space) + c.toUpperCase());

  function bar(label, count, max, side, extra) {
    const share = max > 0 ? Math.max(count > 0 ? 2 : 0, Math.round((100 * count) / max)) : 0;
    return el("div", { class: `bar-row ${side ? sideClass(side) : ""}` },
      el("span", { class: "name", text: label }),
      el("span", { class: "track", role: "img", "aria-label": `${label}: ${number(count)}` }, el("i", { style: `width:${share}%` }), extra),
      el("span", { class: "count", text: number(count) }));
  }

  // ---- The galaxy page ------------------------------------------------------------------------

  function renderStatus(data) {
    const box = $("status");
    const status = data.status;
    const head = el("div", { class: "status-head" },
      el("span", { class: `pill ${data.online ? "on" : "off"}`, text: data.online ? "Online" : "Offline" }),
      el("span", { class: "when", text: data.online ? `Up ${duration(status.uptime || 0)} · updated ${ago(data.age)}`
        : data.updated === null ? "Nothing heard from the game server yet." : `Last heard from ${ago(data.age)}.` }));
    document.querySelector(".kicker")?.classList.toggle("live", data.online);
    if (!data.online) {
      show(box, head, el("p", { text: "The game server isn't running, or isn't reporting. The faction balance below is from the last time it did." }));
      return;
    }
    const figures = el("div", { class: "figures" },
      figure(status.players, "players online"),
      figure(status.battles.running, "battles running"),
      figure(status.battles.queued, "queued for a battle"),
      figure(status.instances.players, `in ${number(status.instances.running)} instance${status.instances.running === 1 ? "" : "s"}`));
    const planets = status.planets || [];
    const most = Math.max(1, ...planets.map((p) => p.players), status.battles.players);
    const rows = planets.map((p) => bar(p.name, p.players, most));
    rows.push(bar("In battles", status.battles.players, most));
    const online = el("div", { class: "bars" }, ...ORDER.map((key) =>
      bar(sideName(key), (status.factions || {})[key] || 0, Math.max(1, status.players), key)));
    show(box, head, figures,
      el("h3", { text: "Where people are" }), el("div", { class: "bars" }, ...rows),
      el("h3", { text: "Online now, by side" }), online);
  }

  function figure(value, label) {
    return el("div", { class: "figure" }, el("b", { text: number(value) }), el("span", { text: label }));
  }

  function renderBalance(data) {
    const box = $("balance");
    const f = data.factions;
    if (!f) return unavailable(box, "No faction numbers yet.");
    const total = ORDER.reduce((sum, k) => sum + (f.characters[k] || 0), 0);
    const online = (data.status && data.status.factions) || {};
    show(box,
      el("p", { class: "key" }, el("span", { text: "Characters" }), el("span", { class: "w", text: "Played in the last 7 days" })),
      el("div", { class: "balance" }, ...ORDER.map((key) => {
        const all = f.characters[key] || 0, week = f.active_7d[key] || 0;
        const pct = (n) => (total > 0 ? Math.max(n > 0 ? 1 : 0, (100 * n) / total) : 0);
        return el("div", { class: `balance-row ${sideClass(key)}` },
          el("span", { class: "name", text: sideName(key) }),
          el("div", {},
            el("span", { class: "track", role: "img", "aria-label": `${sideName(key)}: ${number(all)} character${all === 1 ? "" : "s"}, ${number(week)} played this week` },
              el("i", { style: `width:${pct(all)}%` }), el("i", { class: "week", style: `width:${pct(week)}%` })),
            el("div", { class: "numbers" }, el("b", { text: number(all) }), ` character${all === 1 ? "" : "s"} (${total ? Math.round((100 * all) / total) : 0}%) · `,
              el("b", { text: number(week) }), " played this week", data.online ? [" · ", el("b", { text: number(online[key] || 0) }), " online now"] : null)));
      })));
  }

  // ---- The leaderboards ------------------------------------------------------------------------

  // The boards by group, and what each counts. One the export has and this list doesn't goes under Other.
  const GROUPS = [
    ["Progress", ["experience", "level", "quests", "faction_points"]],
    ["Battles", ["kills", "wins", "captures", "medals", "streak"]],
    ["Houses", ["house_total", "house_average"]],
    ["Casino", ["arcade_brickbreaker", "slots_won", "slots_net_high", "slots_net_low", "slots_pulls", "roulette_won", "roulette_net_high", "roulette_net_low", "roulette_spins"]],
  ];
  const NOTES = {
    experience: "Experience earned in every profession, added up.",
    level: "Each character's highest profession level.",
    faction_points: "Faction Points held now.",
    house_total: "The quality of every piece of decor placed in a house or guild hall, added up. Each player's best house counts.",
    house_average: "The average quality of the decor placed in a house or guild hall with at least 25 pieces. Each player's best house counts.",
    arcade_brickbreaker: "Each player's best game at the casinos' arcade cabinets.",
    slots_net_low: "The furthest anyone has been down, deepest first.",
    roulette_net_low: "The furthest anyone has been down, deepest first.",
  };
  const EMPTY = {
    house_total: "Nobody has decorated a house yet. Place decor in yours to take first place.",
    house_average: "Nobody has 25 pieces of decor in a house yet.",
  };
  const BATTLE_NOTE = "Counts the battles a character has finished.";

  function renderBoards(data) {
    const box = $("boards");
    const boards = (data.boards || []).filter((b) => b.entries && (b.entries.length || EMPTY[b.id]));
    if (!boards.length) return unavailable(box, "No rankings yet: they fill in as people play.");
    const known = new Set(GROUPS.flatMap(([, ids]) => ids));
    const groups = [...GROUPS.map(([name, ids]) => [name, ids.map((id) => boards.find((b) => b.id === id)).filter(Boolean)]),
      ["Other", boards.filter((b) => !known.has(b.id))]].filter(([, list]) => list.length);
    const asked = location.hash.slice(1);
    const board = boards.find((b) => b.id === asked) || groups[0][1][0];
    const [group, shown] = groups.find(([, list]) => list.includes(board));
    const pick = (id) => {
      history.replaceState(null, "", `#${id}`);
      renderBoards(data);
    };
    const tab = (id, text, selected, target) => {
      const button = el("button", { type: "button", id, "aria-pressed": String(selected), text });
      button.addEventListener("click", () => {
        pick(target);
        $(id)?.focus();
      });
      return button;
    };
    const hasDetail = board.entries.some((e) => e.detail);
    const note = NOTES[board.id] || (group === "Battles" ? BATTLE_NOTE : null);
    show(box,
      el("div", { class: "board-tabs groups", role: "group", "aria-label": "Kinds of leaderboard" },
        groups.map(([name, list]) => tab(`group-${name.toLowerCase()}`, name, name === group, list[0].id))),
      el("div", { class: "board-tabs", role: "group", "aria-label": `${group} leaderboards` },
        shown.map((b) => tab(`tab-${b.id}`, b.title, b === board, b.id))),
      el("h2", { text: board.title }),
      note ? el("p", { class: "board-note", text: note }) : null,
      board.entries.length ? el("div", { class: "table-wrap" },
        el("table", { class: "board" },
          el("thead", {}, el("tr", {}, el("th", { class: "rank", text: "#" }), el("th", { text: "Character" }), el("th", { text: "Side" }),
            hasDetail ? el("th", { text: group === "Houses" ? "Planet" : "In" }) : null, el("th", { class: "value", text: titleCase(board.unit) }))),
          el("tbody", {}, board.entries.map((e, i) => el("tr", {},
            el("td", { class: "rank", text: String(i + 1) }),
            el("td", {}, el("a", { href: `/character.html?name=${encodeURIComponent(e.name)}`, text: e.name })),
            el("td", { class: `side ${sideClass(e.faction)}` }, el("span", { class: "dot" }), sideName(e.faction)),
            hasDetail ? el("td", { text: e.detail || "" }) : null,
            el("td", { class: "value", text: board.id === "house_average" ? Number(e.value).toFixed(1) : number(e.value) }))))))
        : el("p", { text: EMPTY[board.id] }));
  }

  async function leaderboardsPage() {
    let data = null;
    const refresh = async () => {
      try {
        data = await load("/leaderboards");
        renderBoards(data);
      } catch {
        if (!data) unavailable($("boards"));
      }
    };
    window.addEventListener("hashchange", () => { if (data) renderBoards(data); });
    await refresh();
    // (Not while someone's on a button or a link in it: drawing it again would drop their place.)
    setInterval(() => { if (!document.hidden && !$("boards").contains(document.activeElement)) refresh(); }, 60000);
  }

  function setupSearch() {
    const input = $("search"), results = $("search-results"), hint = $("search-hint");
    let timer = 0, serial = 0;
    const find = async () => {
      const prefix = input.value.trim();
      const mine = ++serial;
      if (!prefix) {
        show(results);
        hint.textContent = "";
        return;
      }
      try {
        const data = await load(`/characters?prefix=${encodeURIComponent(prefix)}`);
        if (mine !== serial) return;
        const found = data.characters || [];
        hint.textContent = found.length ? "" : "No character starts with that.";
        show(results, ...found.map((c) => el("li", {},
          el("a", { href: `/character.html?name=${encodeURIComponent(c.name)}` },
            el("span", { text: c.name }), el("small", { text: `${sideName(c.faction)} · level ${c.level ?? 1}` })))));
      } catch {
        if (mine !== serial) return;
        show(results);
        hint.textContent = "Search isn't available right now.";
      }
    };
    input.addEventListener("input", () => {
      clearTimeout(timer);
      timer = setTimeout(find, 250);
    });
    $("search-form").addEventListener("submit", (event) => {
      event.preventDefault();
      const name = input.value.trim();
      if (name) location.href = `/character.html?name=${encodeURIComponent(name)}`;
    });
  }

  async function galaxyPage() {
    setupSearch();
    const refresh = async () => {
      let status = null;
      try {
        status = await load("/status");
        renderStatus(status);
        renderBalance(status);
      } catch {
        unavailable($("status"));
        unavailable($("balance"));
      }
    };
    await refresh();
    setInterval(() => { if (!document.hidden) refresh(); }, 60000);
  }

  // ---- A character's page ---------------------------------------------------------------------

  function profileStat(value, label) {
    return el("div", { class: "figure" }, el("b", { text: number(value) }), el("span", { text: label }));
  }

  function renderCharacter(c) {
    const box = $("profile");
    document.title = `${c.name} · SWBFO`;
    const battles = c.battles;
    const kd = battles && battles.deaths > 0 ? (battles.kills / battles.deaths).toFixed(2) : null;
    show(box,
      el("div", { class: `profile-head ${sideClass(c.faction)}` }, el("h1", { text: c.name }),
        el("span", { class: "badge", text: sideName(c.faction) })),
      el("p", { class: "profile-meta", text: [titleCase(c.species), c.professions.length ? `top profession level ${c.level}` : "no profession levels yet",
        c.active ? "played in the last 7 days" : null].filter(Boolean).join(" · ") }),
      c.mayor_of ? el("p", { class: "profile-meta" }, "Mayor of ", c.mayor_of.map((m, i) => [i ? ", " : "", el("strong", { text: m.city }), ` on ${titleCase(m.planet)}`])) : null,
      el("section", {}, el("h2", { text: "Professions" }),
        c.professions.length ? el("div", { class: "levels" }, ...c.professions.map((p) =>
          el("div", { class: "level-row" }, el("span", { class: "name", text: p.name }),
            el("span", { class: "track", role: "img", "aria-label": `${p.name}: level ${p.level} of 100` }, el("i", { style: `width:${p.level}%` })),
            el("span", { class: "num", text: String(p.level) }))))
          : el("p", { text: "None yet." })),
      el("section", {}, el("h2", { text: "Record" }),
        el("div", { class: "stats" },
          profileStat(c.experience, "experience, all professions"), profileStat(c.faction_points, "Faction Points"), profileStat(c.quests, "quests completed"),
          battles ? [profileStat(battles.played, "battles played"), profileStat(battles.wins, "won"), profileStat(battles.kills, "kills"),
            profileStat(battles.deaths, "deaths"), kd ? profileStat(kd, "kills per death") : null, profileStat(battles.captures, "posts captured"),
            profileStat(battles.medals, "medals"), profileStat(battles.best_streak, "best kill streak")] : null)));
  }

  async function characterPage() {
    const name = new URLSearchParams(location.search).get("name") || "";
    const box = $("profile");
    if (!name.trim()) return unavailable(box, "No character given. Search for one on the galaxy page.");
    document.title = `${name} · SWBFO`;
    try {
      renderCharacter((await load(`/character?name=${encodeURIComponent(name.trim())}`)).character);
    } catch (error) {
      if (error.status === 404) {
        show(box, el("h1", { text: name }), el("div", { class: "unavailable", role: "status" },
          el("p", { text: "No character has that name. Profiles refresh every few minutes, so a new character can take a little while to appear." })));
      } else if (error.status === 400) {
        unavailable(box, "That isn't a character name.");
      } else {
        unavailable(box);
      }
    }
  }

  const page = document.body.dataset.page;
  if (page === "galaxy") galaxyPage();
  else if (page === "leaderboards") leaderboardsPage();
  else if (page === "character") characterPage();
})();
