// The starfield behind every page: three depths of stars drifting slowly,
// twinkling a little. Still when the visitor asks for less motion.
const canvas = document.getElementById("stars");
const ctx = canvas && canvas.getContext("2d");
if (ctx) {
  const still = window.matchMedia("(prefers-reduced-motion: reduce)");
  let stars = [];
  let width = 0;
  let height = 0;
  let last = 0;

  const seed = () => {
    const ratio = Math.min(window.devicePixelRatio || 1, 2);
    width = window.innerWidth;
    height = window.innerHeight;
    canvas.width = Math.round(width * ratio);
    canvas.height = Math.round(height * ratio);
    ctx.setTransform(ratio, 0, 0, ratio, 0, 0);
    const count = Math.round((width * height) / 2600);
    stars = Array.from({ length: count }, () => {
      const depth = Math.random();
      return {
        x: Math.random() * width,
        y: Math.random() * height,
        r: 0.3 + depth * depth * 1.3,
        speed: 0.6 + depth * 4,       // px a second, leftward: nearer is faster
        base: 0.25 + depth * 0.65,
        phase: Math.random() * Math.PI * 2,
        rate: 0.4 + Math.random() * 1.6,
        tint: Math.random() < 0.12 ? (Math.random() < 0.5 ? "255,214,150" : "160,205,255") : "235,242,255",
      };
    });
  };

  const draw = (t) => {
    const dt = last ? Math.min((t - last) / 1000, 0.1) : 0;
    last = t;
    ctx.clearRect(0, 0, width, height);
    for (const s of stars) {
      if (!still.matches) {
        s.x -= s.speed * dt;
        if (s.x < -2) {
          s.x = width + 2;
          s.y = Math.random() * height;
        }
      }
      const alpha = still.matches ? s.base : s.base * (0.75 + 0.25 * Math.sin(s.phase + (t / 1000) * s.rate));
      ctx.fillStyle = `rgba(${s.tint},${alpha.toFixed(3)})`;
      ctx.beginPath();
      ctx.arc(s.x, s.y, s.r, 0, Math.PI * 2);
      ctx.fill();
      if (s.r > 1.2) {  // the brightest get a soft halo
        ctx.fillStyle = `rgba(${s.tint},${(alpha * 0.12).toFixed(3)})`;
        ctx.beginPath();
        ctx.arc(s.x, s.y, s.r * 3.2, 0, Math.PI * 2);
        ctx.fill();
      }
    }
  };

  const loop = (t) => {
    draw(t);
    if (!still.matches && !document.hidden) requestAnimationFrame(loop);
  };
  const start = () => {
    last = 0;
    requestAnimationFrame(loop);
  };

  seed();
  start();
  window.addEventListener("resize", () => {
    seed();
    if (still.matches) draw(0);
  });
  document.addEventListener("visibilitychange", () => {
    if (!document.hidden) start();
  });
  still.addEventListener("change", start);
}
