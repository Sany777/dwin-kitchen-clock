const LIST_DAY = ["Monday","Thusday","Wednesday","Thursday","Friday","Saturday","Sanday"]
const NOTIF_PER_DAY = 4;
const INDEX_VARIABLE_STATUS = 2;
const FORMS_LIST = [
  [["Network",["SSID", "PWD"]],["text","32"]],
  [["API", ["City", "Key"]],["text","32"]],
  [["Update", ["Firmware"]],["file",]],
  [["Status", ["Sounds allow","SNTP allow","Security","Weather ok","WiFi STA ok"]],["checkbox",]],
]

function createNotification()
{
  const form = document.createElement("form");
  form.name = "Notification";
  form.action = "";
  const fieldset = document.createElement("fieldset");
  const legend = document.createElement("legend");
  legend.innerText = "Notification";
  fieldset.appendChild(form);
  fieldset.appendChild(legend);
  const tr_head = document.createElement("tr");
  const table = document.createElement("table");
  LIST_DAY.forEach((e,i)=>{
    const th = document.createElement("th");
    th.innerText = e;
    tr_head.appendChild(th);
  })
  const tr_body = document.createElement("tbody");
  for(let row=0; row<NOTIF_PER_DAY; row++){
    const tr_data = document.createElement("tr");
    for(let day=0; day<LIST_DAY.length; day++){
      const td = document.createElement("td");
      const input = document.createElement("input");
      input.type = "time";
      input.name = "notif_"+day+"_"+row;
      input.value = "";
      input.required = true;
      td.appendChild(input);
      tr_data.appendChild(td);
    }
    tr_body.appendChild(tr_data);
  }
  table.appendChild(tr_head);
  table.appendChild(tr_body);
  const submit = document.createElement("input");
  submit.value = "Submit";
  submit.type = "submit";
  form.appendChild(table);
  form.appendChild(submit);
  document.getElementById("settings_forms").appendChild(fieldset);
}



function getSetting()
{
  fetch("/data?", {
    method:"GET",
    body: null,
  })
  .then((r) => {
    if (!r.ok) throw new Error("Не вдалося зчитати налаштування");
    return r.json();
  })
  .then((r) => {
    for(const key in r){
      const value = r[key];
      if(key === "Notification") {
        const notifs = document.forms["Notification"].elements;
        let iter=0;
        for(const inp of notifs){
          if(inp.type === "time"){
            inp.value =  value[iter++] + value[iter++] + ":" + value[iter++]+value[iter++];
          }
        }
       } else if(key === "Status"){
        const flags = Number(value);
        document.forms["Status"].querySelectorAll('input[type="checkbox"]').forEach((checkbox, i) => {
          checkbox.checked = (flags & (1 << i)) !== 0;
        });
      } else if (key === "password_set" || key === "key_set") {
        const input = document.getElementById(key === "password_set" ? "PWD" : "Key");
        input.placeholder = value ? "Збережено" : "Не задано";
       } else {
         const input = document.getElementById(key);
         if (input && input.type !== "password") input.value = value;
      }
    }
   })
  .catch((e) => showModal(e));
}

function createForms()
{
  const containerForms = document.getElementById("settings_forms");
  FORMS_LIST.forEach((data, i)=>{
    const [name, listInput] = data[0];
    const [type, length] = data[1];
    const form = document.createElement("form");
    const container = document.createElement("div");
    const fieldset = document.createElement("fieldset");
    const legend = document.createElement("legend");
    legend.innerText = name;
    fieldset.appendChild(form);
    fieldset.appendChild(legend);
    form.name = name;
    form.action = "";
    const submit = document.createElement("input");
    submit.value = "Submit";
    submit.type = "submit";
    listInput.forEach((inputName, i)=>{
      const label = document.createElement("label");
      label.innerText = inputName;
      const input = document.createElement("input");
      input.type = inputName === "PWD" || inputName === "Key" ? "password" : type;
      if (input.type === "password") input.autocomplete = "new-password";
      input.id = inputName;
      input.name = inputName;
      if(type === "text"){
        input.value = "";
        input.maxLength = length;
        input.placeholder = "Enter "+ inputName;
      } else if(type == "checkbox" && i > INDEX_VARIABLE_STATUS){
        input.disabled = true;
      }
      label.appendChild(input);
      form.appendChild(label);
      if (input.type === "password") {
        const clear = document.createElement("button");
        clear.type = "button";
        clear.textContent = inputName === "PWD" ? "Видалити збережений пароль" : "Видалити збережений ключ";
        clear.addEventListener("click", () => clearCredential(input, clear));
        form.appendChild(clear);
      }
    });
    form.appendChild(submit);
    container.appendChild(fieldset);
    containerForms.appendChild(container);
  });
}

function updateTime() 
{
  const data = "" + Math.trunc(new Date().getTime());
  sendDataForm("time", data);
}

async function getInfo()
{
  await fetch("/getinfo", {
    method: "GET",
    body: null,
  })
    .then((r) => r.json())
    .then((r) => showModal("version idf: " + r.version + "\n"
               +"chip: " + r.chip + "\n"
               + "revision: " + r.revision, true))
    .catch((e) => showModal(e, false));
}

async function clearCredential(input, button) {
  const password = input.id === "PWD";
  const message = password
    ? "Видалити пароль Wi-Fi? Для підключення до захищеної мережі його потрібно буде ввести знову."
    : "Видалити ключ погоди? Оновлення прогнозу відновиться після введення нового ключа.";
  if (!window.confirm(message)) return;
  button.disabled = true;
  const timeout = new AbortController();
  const watchdog = setTimeout(() => timeout.abort(), 8000);
  try {
    const response = await fetch("/api/v1/credentials/clear", {
      method: "POST",
      headers: {
        "Content-Type": "text/plain; charset=utf-8",
        "X-Kitchen-Clock-Intent": "clear-credential",
      },
      signal: timeout.signal,
      body: password ? "wifi" : "weather",
    });
    if (!response.ok) throw new Error(await response.text());
    input.value = "";
    input.placeholder = "Не задано";
    showModal("Видалено", true);
  } catch (error) {
    showModal(error.name === "AbortError" ? "Час очікування минув. Зчитайте стан налаштувань." : error.message, false);
  } finally {
    clearTimeout(watchdog);
    button.disabled = false;
  }
}

createForms();
createNotification();

const agendaForm = document.getElementById("agenda-form");
const agendaPanel = document.getElementById("agenda-panel");
const agendaRows = document.getElementById("agenda-rows");
const agendaControls = document.getElementById("agenda-controls");
const agendaStatus = document.getElementById("agenda-status");
const agendaLoad = document.getElementById("agenda-load");
const agendaAdd = document.getElementById("agenda-add");
const agendaLimit = 12;
let agendaLoaded = false;
let agendaDirty = false;

function agendaField(labelText, type, value) {
  const label = document.createElement("label");
  label.textContent = labelText;
  const input = document.createElement("input");
  input.type = type;
  input.value = value;
  input.required = true;
  label.appendChild(input);
  return { label, input };
}

function addAgendaRow(date = "", time = "", title = "") {
  const row = document.createElement("div");
  row.className = "agenda-row";
  const day = agendaField("Дата", "date", date);
  day.input.min = "2000-01-01";
  day.input.max = "9999-12-31";
  const hour = agendaField("Час", "time", time);
  const name = agendaField("Назва", "text", title);
  name.input.maxLength = 24;
  const remove = document.createElement("button");
  remove.type = "button";
  remove.textContent = "Видалити";
  remove.addEventListener("click", () => {
    const next = row.nextElementSibling?.querySelector("input");
    row.remove();
    agendaDirty = true;
    agendaAdd.disabled = false;
    (next || agendaAdd).focus();
  });
  row.append(day.label, hour.label, name.label, remove);
  agendaRows.appendChild(row);
  agendaAdd.disabled = agendaRows.children.length >= agendaLimit;
  return day.input;
}

function validAgendaDateTime(date, time) {
  if (!/^[2-9][0-9]{3}-[0-9]{2}-[0-9]{2}$/.test(date) ||
      !/^(?:[01][0-9]|2[0-3]):[0-5][0-9]$/.test(time)) return false;
  const stamp = new Date(date + "T00:00:00Z");
  return Number.isFinite(stamp.getTime()) && stamp.toISOString().slice(0, 10) === date;
}

function loadAgendaRows(text) {
  const normalized = text.replace(/\r\n/g, "\n").replace(/[\r\n]$/, "");
  const lines = normalized ? normalized.split("\n") : [];
  const entries = lines.map((line) => /^(\d{4}-\d\d-\d\d) (\d\d:\d\d) \| ([ -~]{1,24})$/.exec(line));
  if (entries.length > agendaLimit || entries.some((entry) => !entry || !validAgendaDateTime(entry[1], entry[2]))) {
    throw new Error("Пристрій повернув події в невідомому форматі.");
  }
  agendaRows.replaceChildren();
  entries.forEach((entry) => addAgendaRow(entry[1], entry[2], entry[3]));
  agendaAdd.disabled = entries.length >= agendaLimit;
}

function serializeAgenda() {
  return [...agendaRows.children].map((row) => {
    const [date, time, title] = row.querySelectorAll("input");
    if (!validAgendaDateTime(date.value, time.value)) {
      throw new Error("Перевірте дату й час події.");
    }
    if (!/^[ -~]{1,24}$/.test(title.value)) {
      title.focus();
      throw new Error("Назва має містити від 1 до 24 друкованих символів ASCII.");
    }
    return date.value + " " + time.value + " | " + title.value;
  }).join("\n");
}

async function updateAgenda(method) {
  if (agendaLoad.disabled) return;
  const reading = method === "GET";
  let body;
  if (!reading) {
    if (!agendaLoaded || !agendaForm.reportValidity()) return;
    try {
      body = serializeAgenda();
    } catch (error) {
      agendaStatus.textContent = error.message;
      return;
    }
  }
  agendaControls.disabled = true;
  agendaLoad.disabled = true;
  agendaStatus.textContent = reading ? "Зчитування…" : "Збереження…";
  const timeout = new AbortController();
  const watchdog = setTimeout(() => timeout.abort(), 8000);
  try {
    const response = await fetch("/agenda", {
      method,
      cache: "no-store",
      signal: timeout.signal,
      ...(reading ? {} : { headers: { "Content-Type": "text/plain; charset=utf-8" }, body }),
    });
    const text = await response.text();
    if (!response.ok) throw new Error(text || "Помилка запиту");
    if (reading) {
      loadAgendaRows(text);
      agendaLoaded = true;
    } else {
      document.dispatchEvent(new Event("dashboard-refresh"));
    }
    agendaDirty = false;
    agendaStatus.textContent = reading ? "Події зчитано." : "Події збережено.";
  } catch (error) {
    agendaStatus.textContent = error.name === "AbortError" ? "Пристрій не відповів вчасно." : error.message;
  } finally {
    clearTimeout(watchdog);
    agendaLoad.disabled = false;
    agendaControls.disabled = !agendaLoaded;
  }
}

agendaPanel.addEventListener("toggle", () => {
  if (agendaPanel.open && !agendaLoaded) updateAgenda("GET");
});
agendaLoad.addEventListener("click", () => {
  if (!agendaDirty || window.confirm("Відкинути незбережені зміни подій?")) updateAgenda("GET");
});
agendaAdd.addEventListener("click", () => {
  if (agendaRows.children.length >= agendaLimit) return;
  addAgendaRow().focus();
  agendaDirty = true;
});
agendaForm.addEventListener("input", () => { agendaDirty = true; });
agendaForm.addEventListener("submit", (event) => {
  event.preventDefault();
  updateAgenda("POST");
});
