// The website's account pages: forms posting to the accounts API (/api).
import { TURNSTILE_SITE_KEY } from "./config.js";

export async function api(path, body, method = "POST") {
  const response = await fetch(`/api/${path}`, {
    method,
    headers: body ? { "Content-Type": "application/json" } : {},
    body: body ? JSON.stringify(body) : undefined,
    credentials: "same-origin",
  });
  let data = {};
  try {
    data = await response.json();
  } catch {
    // an empty or non-JSON answer
  }
  if (!response.ok) throw new Error(data.error || `something went wrong (${response.status})`);
  return data;
}

export function say(element, text, good = false) {
  element.textContent = text;
  element.className = `message ${good ? "good" : "bad"}`;
}

// A Turnstile bot check in `container`; returns a function giving its token.
export function botCheck(container) {
  let id = null;
  const render = () => {
    id = window.turnstile.render(container, { sitekey: TURNSTILE_SITE_KEY, theme: "dark" });
  };
  if (window.turnstile) render();
  else window.addEventListener("turnstile-ready", render, { once: true });
  return {
    token: () => (id !== null ? window.turnstile.getResponse(id) : ""),
    reset: () => id !== null && window.turnstile.reset(id),
  };
}

// Submits a form through `handler`, disabling it meanwhile and showing the result.
export function wire(form, message, handler) {
  form.addEventListener("submit", async (event) => {
    event.preventDefault();
    const button = form.querySelector("button[type=submit]");
    button.disabled = true;
    say(message, "");
    try {
      const text = await handler(Object.fromEntries(new FormData(form)));
      if (text) say(message, text, true);
    } catch (e) {
      say(message, e.message);
    } finally {
      button.disabled = false;
    }
  });
}
