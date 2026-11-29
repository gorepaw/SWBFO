// The front page's screenshots: open one full size; arrow keys step through.
const box = document.getElementById("lightbox");
const links = [...document.querySelectorAll(".shot a")];
if (box && links.length) {
  const img = box.querySelector("img");
  const caption = box.querySelector("p b");
  const count = box.querySelector("p span");
  let at = 0;
  const show = (i) => {
    at = (i + links.length) % links.length;
    img.src = links[at].href;
    img.alt = links[at].querySelector("img").alt;
    // "In battle" and "Felucia" sit in separate lines on the card; joined here, with a gap.
    const fig = links[at].closest("figure").querySelector("figcaption");
    const kind = fig.querySelector("b")?.textContent.trim() ?? "";
    const place = [...fig.childNodes].filter((n) => n.nodeName !== "B").map((n) => n.textContent).join("").trim();
    caption.textContent = kind ? `${kind} · ${place}` : place;
    count.textContent = `${at + 1} / ${links.length}`;
  };
  links.forEach((a, i) =>
    a.addEventListener("click", (e) => {
      e.preventDefault();
      show(i);
      box.showModal();
    }),
  );
  box.addEventListener("click", (e) => {
    if (e.target === box || e.target === img) box.close();
  });
  document.addEventListener("keydown", (e) => {
    if (!box.open) return;
    if (e.key === "ArrowRight") show(at + 1);
    if (e.key === "ArrowLeft") show(at - 1);
  });
}
