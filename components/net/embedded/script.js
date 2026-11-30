
const modal = window.document.getElementById("modal");
let modalTimeout;

function serverExit() 
{
  sendDataForm("close");
  document.getElementById("exit").classList.add("danger");
}

function reloadPage() 
{
  location.reload();
}

function showModal(str, success) 
{
  if(str == "TypeError: Failed to fetch"){
    str = "No connection";
  }
  if (!modal) return;
  modal.hidden = false;
  modal.classList.add("show");
  if(success)modal.style["background-color"] = "green";
  else modal.style["background-color"] = "red";
  modal.innerText = str;
  modal.style.marginTop = window.pageYOffset / 2 + "px";
  modal.style.left = window.innerWidth / 3 + "px";
  modal.style.marginTop = "50%";
  clearTimeout(modalTimeout);
  modalTimeout = setTimeout(() => {
    modal.hidden = true;
    modal.style.marginTop = "150px";
    modal.classList.remove("show");
  }, 3500);
}


document.body.addEventListener("submit", (e) => {
  if (e.defaultPrevented || !e.target.name) return;
  e.preventDefault();
  e.stopPropagation();
  sendData(e.target.name);
});

function sendData(formName)
{
  const  js = {};
  const arr = [];
  let data = null;
  let flags = 0;
  let i=0;
  const childsList = document.forms[formName];
  if(childsList){
    for(const child of childsList){
        let value = child.value;
        if(value){
          if(["text", "number", "password"].includes(child.type)){
            if(!data)data = js;
            js[child.name] = value;
          } else if(child.type === "color"){
            if(!data)data = js;
            const red = parseInt(value.substring(1, 3), 16)>>3;
            const green = parseInt(value.substring(3, 5), 16)>>2;
            const blue = parseInt(value.substring(5, 7), 16)>>3;
            let color = red<<11 | green<<5 | blue;
            js[child.name] = color;
          } else if(child.type === "file"){
            data = child.files[0];
            break;
        } else if(child.type === "time"){
            if(!data)data = arr;
            const arr_time = value.split(':');
            arr.push(arr_time[0], arr_time[1]);
        } else if(child.type === "textarea"){
          data = value+"";
          break;
        } else if(child.type === "checkbox"){
          if(child.disabled){
            data = flags;
            break;
          }
          if(child.checked){
            flags |= 1<<i;
          }
          i++;
        }
      }
    }
  }
  if(data === js){
    data = JSON.stringify(js);
  } else if(data === arr){
    data = arr.join('');
  }
  sendDataForm(formName, data);
}


async function sendDataForm(path, data) 
{
  let res = true;
  await fetch("/"+ path, {
    method: "POST",
    body: data,
  })
    .then((r) => {
      if(!r.ok)res = false; 
      return r.text()
    })
    .then((r) => showModal(r, res))
    .catch((e) => showModal(e, false));
}

function portalRead(key, fallback) {
  try {
    return localStorage.getItem("kitchen-clock." + key) ?? fallback;
  } catch {
    return fallback;
  }
}

function portalWrite(key, value) {
  try {
    localStorage.setItem("kitchen-clock." + key, value);
  } catch {
    return;
  }
}

(() => {
  const dashboard = document.querySelector("[data-dashboard]");
  if (!dashboard) return;

  const fields = new Map([...dashboard.querySelectorAll("[data-dash]")]
    .map((element) => [element.dataset.dash, element]));
  const put = (key, value) => {
    const element = fields.get(key);
    if (element && element.textContent !== value) element.textContent = value;
  };
  const pad = (value) => String(value).padStart(2, "0");
  const decimal = new Intl.NumberFormat("uk", { maximumFractionDigits: 1 });
  const currency = new Intl.NumberFormat("uk", { minimumFractionDigits: 2, maximumFractionDigits: 2 });
  const refreshMs = 15000;
  let units = portalRead("units", "c");
  let state;
  let receivedAt;
  let request;
  let poll;
  let tick;
  let failures = 0;

  function temperature(value) {
    return units === "f" ? decimal.format(value * 1.8 + 32) + " °F" : decimal.format(value) + " °C";
  }

  function freshness(age, threshold) {
    if (age < 0) return "Даних ще немає";
    const elapsed = age + Math.floor((performance.now() - receivedAt) / 1000);
    const time = elapsed < 60 ? "щойно" : elapsed < 3600
      ? Math.floor(elapsed / 60) + " хв тому" : Math.floor(elapsed / 3600) + " год тому";
    return (elapsed >= threshold ? "Застарілі дані · " : "Оновлено ") + time;
  }

  function renderTime() {
    if (!state) return;
    const elapsed = Math.floor((performance.now() - receivedAt) / 1000);
    const clock = /^(\d{2}):(\d{2}):(\d{2})$/.exec(state.clock);
    if (clock) {
      const seconds = (+clock[1] * 3600 + +clock[2] * 60 + +clock[3] + elapsed) % 86400;
      put("clock", [Math.floor(seconds / 3600), Math.floor(seconds / 60) % 60, seconds % 60].map(pad).join(":"));
    } else {
      put("clock", "Час не задано");
    }
    const left = Math.max(0, state.timer_s - elapsed);
    const minutes = pad(Math.floor(left / 60) % 60) + ":" + pad(left % 60);
    const duration = left >= 3600 ? pad(Math.floor(left / 3600)) + ":" + minutes : minutes;
    put("timer", left > 0 ? duration : "Таймер не запущено");
    put("weather-age", freshness(state.weather.age_s, 54000));
    put("room-age", freshness(state.room.age_s, 180));
    put("rates-age", freshness(state.rates.age_s, 54000));
  }

  function render() {
    if (!state) return;
    const { weather, room, rates, events } = state;
    put("weather", weather.age_s < 0 ? "—" : [
      weather.city, temperature(weather.temperature_c), weather.description,
      "Опади " + weather.rain_percent + "%"
    ].filter(Boolean).join(" · "));
    put("room", room.age_s < 0 ? "—" : temperature(room.temperature_c) + " · " + decimal.format(room.humidity_percent) + "%");
    put("rates", rates.age_s < 0 ? "—" : "USD " + currency.format(rates.usd_uah) + " · EUR " + currency.format(rates.eur_uah));
    put("device", state.firmware + " · " + Math.floor(state.uptime_s / 60) + " хв роботи · " +
      Math.floor(state.free_heap_bytes / 1024) + " КіБ вільної пам’яті");
    const list = fields.get("events");
    if (list) {
      const descriptions = events.map((event) => pad(event.hour) + ":" + pad(event.minute) + " · " + event.title);
      list.replaceChildren(...(descriptions.length ? descriptions : ["Немає майбутніх подій"]).map((description) => {
        const item = document.createElement("li");
        item.textContent = description;
        return item;
      }));
    }
    renderTime();
  }

  async function refresh() {
    if (document.hidden || request) return;
    const controller = new AbortController();
    request = controller;
    const timeout = setTimeout(() => controller.abort(), 8000);
    try {
      const response = await fetch("/api/v1/dashboard", { cache: "no-store", signal: controller.signal });
      if (!response.ok) throw new Error(String(response.status));
      const next = await response.json();
      if (next.version !== 1) throw new Error("dashboard version");
      if (document.hidden || controller.signal.aborted) return;
      state = next;
      receivedAt = performance.now();
      failures = 0;
      render();
      put("connection", state.station_connected ? "ESP32 підключено до Wi-Fi" : "Локальний доступ до ESP32");
    } catch {
      if (!document.hidden && controller.signal.reason !== "hidden") {
        failures += 1;
        put("connection", state ? "Зв’язок втрачено · останні дані" : "Пристрій не відповідає");
      }
    } finally {
      clearTimeout(timeout);
      request = undefined;
      if (!document.hidden) {
        const delay = controller.signal.reason === "hidden" ? 0 : Math.min(120000, refreshMs * 2 ** failures);
        poll = setTimeout(refresh, delay);
      }
    }
  }

  function syncVisibility() {
    clearTimeout(poll);
    clearInterval(tick);
    if (document.hidden) {
      request?.abort("hidden");
    } else {
      renderTime();
      refresh();
      tick = setInterval(renderTime, 1000);
    }
  }

  const theme = document.getElementById("portal-theme");
  document.body.dataset.theme = portalRead("theme", "auto");
  if (theme) {
    theme.value = document.body.dataset.theme;
    theme.addEventListener("change", () => {
      document.body.dataset.theme = theme.value;
      portalWrite("theme", theme.value);
    });
  }
  const unitSelect = document.getElementById("portal-units");
  if (unitSelect) {
    unitSelect.value = units;
    unitSelect.addEventListener("change", () => {
      units = unitSelect.value;
      portalWrite("units", units);
      render();
    });
  }
  document.querySelectorAll("[data-portal-card]").forEach((control) => {
    const key = control.dataset.portalCard;
    const card = dashboard.querySelector('[data-card="' + key + '"]');
    control.checked = portalRead(key, "show") === "show";
    card.hidden = !control.checked;
    control.addEventListener("change", () => {
      card.hidden = !control.checked;
      portalWrite(key, control.checked ? "show" : "hide");
    });
  });
  document.addEventListener("dashboard-refresh", () => {
    clearTimeout(poll);
    refresh();
  });
  document.addEventListener("visibilitychange", syncVisibility);
  syncVisibility();
})();
