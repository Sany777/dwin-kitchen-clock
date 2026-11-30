(() => {
  const tank = document.getElementById("aquarium");
  const pause = document.getElementById("aqua-pause");
  const speed = document.getElementById("aqua-speed");
  const light = document.getElementById("aqua-light");
  const motion = matchMedia("(prefers-reduced-motion: reduce)");
  const fish = [...tank.querySelectorAll(".fish")].map((element, index) => ({
    element,
    x: .12 + index * .17,
    y: .20 + (index * 3 % 5) * .13,
    direction: index % 2 === 0 ? 1 : -1,
    velocity: .05 + index * .014,
    phase: index * 1.4,
  }));
  let paused = portalRead("aqua-paused", motion.matches ? "yes" : "no") === "yes";
  let frame = 0;
  let previous = 0;
  let elapsed = 0;
  let width = 0;
  let height = 0;
  speed.value = portalRead("aqua-speed", "1");
  light.value = portalRead("aqua-light", "auto");

  function draw() {
    for (const animal of fish) {
      const bob = Math.sin(elapsed * 1.8 + animal.phase) * .032;
      const x = (.06 + animal.x * .75) * width;
      const y = (animal.y + bob) * height;
      animal.element.style.transform = "translate(" + x + "px," + y + "px) scaleX(" + animal.direction + ")";
    }
  }

  function swim(now) {
    const dt = previous ? Math.min((now - previous) / 1000, .05) : 0;
    previous = now;
    elapsed += dt;
    for (const animal of fish) {
      animal.x += animal.direction * animal.velocity * Number(speed.value) * dt;
      if (animal.x <= 0 || animal.x >= 1) {
        animal.x = Math.max(0, Math.min(1, animal.x));
        animal.direction = animal.x === 0 ? 1 : -1;
      }
    }
    draw();
    frame = requestAnimationFrame(swim);
  }

  function syncMotion() {
    cancelAnimationFrame(frame);
    previous = 0;
    pause.textContent = paused ? "Відновити рух" : "Призупинити";
    if (!paused && !document.hidden) frame = requestAnimationFrame(swim);
  }

  function syncLight() {
    const displayed = document.querySelector('[data-dash="clock"]').textContent;
    const hour = /^\d\d:/.test(displayed) ? Number(displayed.slice(0, 2)) : new Date().getHours();
    tank.dataset.light = light.value === "auto" ? (hour >= 7 && hour < 20 ? "day" : "night") : light.value;
  }

  new ResizeObserver(([entry]) => {
    width = entry.contentRect.width;
    height = entry.contentRect.height;
    draw();
  }).observe(tank);
  new MutationObserver(syncLight).observe(document.querySelector('[data-dash="clock"]'), { childList: true });
  pause.addEventListener("click", () => {
    paused = !paused;
    portalWrite("aqua-paused", paused ? "yes" : "no");
    syncMotion();
  });
  speed.addEventListener("change", () => portalWrite("aqua-speed", speed.value));
  light.addEventListener("change", () => {
    portalWrite("aqua-light", light.value);
    syncLight();
  });
  motion.addEventListener("change", (event) => {
    if (portalRead("aqua-paused", "") !== "") return;
    paused = event.matches;
    syncMotion();
  });
  document.addEventListener("visibilitychange", syncMotion);
  syncLight();
  syncMotion();
})();
