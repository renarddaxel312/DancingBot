const $ = (id) => document.getElementById(id);
const rad = (value) => value * Math.PI / 180;
let status = null;
let socket = null;
let selected = 0;
let restDirty = false;
const idle = [0, 0.12, 1.05, -0.45, 0];

function headers() {
  return { "Content-Type": "application/json", "X-Dancing-Robot": "1" };
}

async function api(path, body) {
  const response = await fetch(path, {
    method: body === undefined ? "GET" : "POST",
    headers: headers(),
    credentials: "same-origin",
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  const text = await response.text();
  let data = {};
  if (text) {
    try { data = JSON.parse(text); } catch (error) { data = { raw: text }; }
  }
  if (!response.ok) {
    const failure = new Error(data.message || "refusé");
    failure.status = response.status;
    throw failure;
  }
  return data;
}

function toast(text) {
  $("toast").textContent = text || "";
}

function showApp(on) {
  $("login").hidden = on;
  $("app").hidden = !on;
}

function fact(name, value) {
  return `<dt>${name}</dt><dd>${value}</dd>`;
}

function render(data) {
  status = data;
  const spotify = data.spotify || "non configure";
  $("facts").innerHTML = [
    fact("État", data.state || "—"),
    fact("Wi-Fi", `${data.wifi || "—"} ${data.ssid || ""} ${data.ip || ""}`),
    fact("Nom", data.mdns || "dancingrobot.local"),
    fact("Heure NTP", data.timeValid ? "valide" : "en attente"),
    fact("Spotify", spotify),
    fact("Lecture", data.playing ? "oui" : "non"),
    fact("Morceau", data.track || "—"),
    fact("Artiste", data.artist || "—"),
    fact("Appareil", data.device || "—"),
    fact("Progression", `${data.progressMs || 0} / ${data.durationMs || 0} ms`),
    fact("BPM manuel", data.bpm ?? "—"),
    fact("Tempo", data.musicTempo ? Number(data.musicBpm).toFixed(1) : "non mesuré"),
    fact("Danceability", data.musicDanceability ? Number(data.danceability).toFixed(2) : "non mesuré"),
    fact("Énergie musicale", data.musicEnergy ? Number(data.musicEnergyValue).toFixed(2) : "non mesuré"),
    fact("Valence", data.musicValence ? Number(data.valence).toFixed(2) : "non mesuré"),
    fact("Acousticness", data.musicAcousticness ? Number(data.acousticness).toFixed(2) : "non mesuré"),
    fact("Loudness", data.musicLoudness ? `${Number(data.loudness).toFixed(1)} dB` : "non mesuré"),
    fact("Genre", data.musicGenre || "—"),
    fact("Calcul", data.danceComputed || "—"),
    fact("Audio PC", data.audioFresh ? "reçu" : "absent"),
    fact("Alpha tête", Number(data.audioAlpha || 0).toFixed(2)),
    fact("Énergie cible", data.energy ?? "—"),
    fact("Énergie filtrée", data.energyFiltered ?? "—"),
    fact("Servos", data.driveServos ? "suivent la simulation" : "simulation seule"),
    fact("Repos", data.restDefined ? "validé" : "à définir"),
    fact("Armé", data.armed ? "oui" : "non"),
    fact("Mémoire", `${data.heap || 0} o`),
    fact("Uptime", `${Math.round((data.uptimeMs || 0) / 1000)} s`),
    fact("Boucles", `servos ${data.servoHz || 0} Hz, danse ${data.danceHz || 0} Hz, LED ${data.ledHz || 0} Hz`),
  ].join("");
  const bars = $("bars");
  bars.replaceChildren();
  const apiLog = $("api-log");
  if (apiLog) {
    apiLog.replaceChildren();
    (data.apiLogs || []).forEach((line) => {
      const item = document.createElement("li");
      item.textContent = line;
      apiLog.append(item);
    });
    if ((data.apiLogs || []).length === 0) {
      const item = document.createElement("li");
      item.textContent = "Aucune réponse pour l'instant.";
      apiLog.append(item);
    }
  }
  (data.spectrum || [0, 0, 0, 0, 0, 0, 0, 0]).forEach((value) => {
    const span = document.createElement("span");
    span.style.height = `${4 + Math.max(0, Math.min(1, value)) * 68}px`;
    bars.append(span);
  });
  const form = $("dance-form");
  if (document.activeElement && document.activeElement.form !== form) {
    form.bpm.value = data.bpm ?? 124;
    form.energy.value = Math.round((data.energy || 0) * 100);
    form.phase.value = Math.round((data.phase || 0) * 180 / Math.PI);
    form.wrist.value = Math.round((data.wrist || 0) * 180 / Math.PI);
    form.style.value = data.style || "groove";
    form.mode.value = data.danceMode || "reference";
    form.brightness.value = data.brightness || 25;
    form.spotifyAuto.checked = !!data.spotifyAuto;
  }
  const restForm = $("rest-form");
  const restState = $("rest-state");
  if (restState) {
    restState.textContent = data.restDefined
      ? "Position validée. Le repos automatique est actif."
      : "Pas encore validée.";
  }
  if (restForm && !restDirty && !(document.activeElement && document.activeElement.form === restForm)) {
    const pulses = data.restDefined && data.restPulses
      ? data.restPulses
      : (data.joints || []).map((joint) => joint.pulse);
    ["p0", "p1", "p2", "p3", "p4"].forEach((name, index) => {
      if (pulses[index] != null) {
        restForm.elements[name].value = pulses[index];
      }
    });
  }
  const joint = (data.joints || [])[selected];
  if (joint) {
    $("joint-readout").textContent =
      `Axe ${selected} : consigne ${joint.commanded.toFixed(3)} rad, impulsion ${joint.pulse} µs, ` +
      `${joint.calibrated ? "calibré" : "non calibré"}, ${joint.inverted ? "inversé" : "sens direct"}`;
    const limits = $("joint-form");
    if (document.activeElement && document.activeElement.form !== limits) {
      limits.minPulse.value = joint.minPulse;
      limits.neutral.value = joint.neutral;
      limits.maxPulse.value = joint.maxPulse;
      limits.velocity.value = joint.velocity;
      limits.accel.value = joint.accel;
    }
  }
  const known = $("known");
  known.replaceChildren();
  (data.networks || []).forEach((name, index) => {
    const item = document.createElement("li");
    item.textContent = name + " ";
    const button = document.createElement("button");
    button.type = "button";
    button.textContent = "Retirer";
    button.addEventListener("click", async () => {
      try {
        const reply = await api("/api/wifi/forget", { index });
        toast(reply.message || "retiré");
      } catch (error) {
        toast(error.message);
      }
    });
    item.append(button);
    known.append(item);
  });
  $("link").textContent = data.portal
    ? `Portail ${data.ip || "192.168.4.1"}`
    : `${data.mdns || "dancingrobot.local"} ${data.ip || ""}`;
  draw();
}

function angles() {
  if (!status || !status.joints) {
    return idle.slice();
  }
  return status.joints.map((joint) => ($("use-sim").checked ? joint.simulated : joint.commanded));
}

function cross(a, b) {
  return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
}
function norm(v) {
  const n = Math.hypot(v[0], v[1], v[2]) || 1;
  return [v[0] / n, v[1] / n, v[2] / n];
}
function add(a, b, scale) {
  return [a[0] + b[0] * scale, a[1] + b[1] * scale, a[2] + b[2] * scale];
}

function chain(q) {
  const yaw = q[0];
  let pitch = 0;
  let pos = [0, 0, 0];
  const points = [pos];
  const step = (length, nextPitch) => {
    const dir = [Math.sin(nextPitch) * Math.sin(yaw), Math.cos(nextPitch), Math.sin(nextPitch) * Math.cos(yaw)];
    pos = add(pos, dir, length);
    points.push(pos);
    return dir;
  };
  step(34, 0);
  pitch = q[1];
  step(76, pitch);
  pitch += q[2];
  step(68, pitch);
  pitch += q[3];
  const dir = step(16, pitch);
  return { points, dir: norm(dir) };
}

function project(point, camera, width, height) {
  const cy = Math.cos(camera.yaw);
  const sy = Math.sin(camera.yaw);
  const cp = Math.cos(camera.pitch);
  const sp = Math.sin(camera.pitch);
  const x = point[0] * cy - point[2] * sy;
  const z0 = point[0] * sy + point[2] * cy;
  const y = point[1] * cp - z0 * sp;
  const z = point[1] * sp + z0 * cp;
  const scale = 280 / (z + camera.distance);
  return [width / 2 + x * scale, height * 0.72 - y * scale];
}

const camera = { yaw: 0.7, pitch: 0.35, distance: 260 };
let drag = null;

function draw() {
  const canvas = $("stage");
  const ctx = canvas.getContext("2d");
  const width = canvas.width;
  const height = canvas.height;
  ctx.clearRect(0, 0, width, height);
  ctx.fillStyle = "#0d1016";
  ctx.fillRect(0, 0, width, height);
  const q = angles();
  const model = chain(q);
  ctx.strokeStyle = "#d7deea";
  ctx.lineWidth = 8;
  ctx.lineCap = "round";
  ctx.beginPath();
  model.points.forEach((point, index) => {
    const p = project(point, camera, width, height);
    if (index === 0) ctx.moveTo(p[0], p[1]);
    else ctx.lineTo(p[0], p[1]);
  });
  ctx.stroke();
  const tip = model.points[model.points.length - 1];
  const helper = Math.abs(model.dir[1]) > 0.9 ? [1, 0, 0] : [0, 1, 0];
  let u = norm(cross(model.dir, helper));
  let v = norm(cross(model.dir, u));
  const roll = q[4] || 0;
  const c = Math.cos(roll);
  const s = Math.sin(roll);
  const ur = [u[0] * c + v[0] * s, u[1] * c + v[1] * s, u[2] * c + v[2] * s];
  const vr = [-u[0] * s + v[0] * c, -u[1] * s + v[1] * c, -u[2] * s + v[2] * c];
  for (let y = 0; y < 8; y += 1) {
    for (let x = 0; x < 8; x += 1) {
      const eye = (y === 2 || y === 3) && (x === 2 || x === 5);
      const smile = y === 5 && x > 1 && x < 6;
      const local = add(add(tip, ur, (x - 3.5) * 5), vr, (y - 3.5) * 5);
      const p = project(local, camera, width, height);
      ctx.fillStyle = eye || smile ? "#7dcea0" : "#243044";
      ctx.fillRect(p[0] - 2, p[1] - 2, 4, 4);
    }
  }
  ctx.fillStyle = "#a7b0c0";
  ctx.font = "14px sans-serif";
  ctx.fillText($("use-sim").checked ? "Simulation" : "Consigne envoyée", 16, 28);
}

function connectSocket() {
  if (socket) socket.close();
  const proto = location.protocol === "https:" ? "wss" : "ws";
  socket = new WebSocket(`${proto}://${location.host}/ws`);
  socket.addEventListener("message", (event) => {
    try { render(JSON.parse(event.data)); } catch (error) { toast("trame illisible"); }
  });
}

async function boot() {
  try {
    const data = await api("/api/status");
    showApp(true);
    render(data);
    connectSocket();
  } catch (error) {
    if (error.status === 401) {
      showApp(false);
      return;
    }
    $("banner").hidden = false;
    $("banner").textContent = "API du robot injoignable. Le schéma utilise la pose de repos de la simulation.";
    showApp(true);
    $("login").hidden = true;
    render({
      state: "HORS LIGNE",
      wifi: "api absente",
      mdns: "dancingrobot.local",
      spotify: "non configure",
      bpm: 124,
      energy: 0.65,
      energyFiltered: 0,
      phase: Math.PI / 2,
      wrist: 80 * Math.PI / 180,
      style: "groove",
      danceMode: "adaptive",
      face: "face",
      brightness: 25,
      spectrum: [0, 0, 0, 0, 0, 0, 0, 0],
      joints: idle.map((value) => ({
        commanded: 0, simulated: value, pulse: 1500, minPulse: 1100, maxPulse: 1900,
        neutral: 1500, velocity: 1.2, accel: 3, calibrated: false, inverted: false,
      })),
      networks: [],
    });
  }
}

document.querySelectorAll("nav button").forEach((button) => {
  button.addEventListener("click", () => {
    document.querySelectorAll("nav button").forEach((item) => item.classList.remove("active"));
    button.classList.add("active");
    document.querySelectorAll(".view").forEach((view) => {
      view.hidden = view.id !== button.dataset.view;
    });
    if (button.dataset.view === "arm") draw();
  });
});

$("login-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  try {
    await api("/api/login", { password: $("password").value });
    $("password").value = "";
    $("login-error").hidden = true;
    await boot();
  } catch (error) {
    $("login-error").hidden = false;
  }
});

$("dance-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const form = event.target;
  try {
    const reply = await api("/api/dance", {
      bpm: Number(form.bpm.value),
      energy: Number(form.energy.value) / 100,
      phase: Number(form.phase.value),
      wrist: Number(form.wrist.value),
      style: form.style.value,
      mode: form.mode.value,
      brightness: Number(form.brightness.value),
      spotifyAuto: form.spotifyAuto.checked,
    });
    toast(reply.message || "enregistré");
  } catch (error) {
    toast(error.message);
  }
});

function restPulseList() {
  const form = $("rest-form");
  return ["p0", "p1", "p2", "p3", "p4"].map((name) => Number(form.elements[name].value));
}

async function postRest(action, withPulses) {
  const body = { action };
  if (withPulses) {
    body.pulses = restPulseList();
  }
  const reply = await api("/api/control", body);
  toast(reply.message || "ok");
  if (action === "rest_save") {
    restDirty = false;
  }
}

$("rest-form").addEventListener("input", () => {
  restDirty = true;
});
$("rest-current").addEventListener("click", () => {
  const form = $("rest-form");
  (status && status.joints ? status.joints : []).forEach((joint, index) => {
    form.elements[`p${index}`].value = joint.pulse;
  });
  restDirty = true;
});
$("rest-try").addEventListener("click", async () => {
  try {
    restDirty = true;
    await postRest("rest_try", true);
  } catch (error) {
    toast(error.message);
  }
});
$("rest-go").addEventListener("click", async () => {
  try {
    await postRest("rest_go", false);
  } catch (error) {
    toast(error.message);
  }
});
$("rest-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  try {
    await postRest("rest_save", true);
  } catch (error) {
    toast(error.message);
  }
});

$("spotify-forget").addEventListener("click", async () => {
  try {
    const reply = await api("/api/spotify/forget", {});
    toast(reply.message || "spotify retiré");
  } catch (error) {
    toast(error.message);
  }
});

document.querySelectorAll("[data-act]").forEach((button) => {
  button.addEventListener("click", async () => {
    try {
      const reply = await api("/api/control", { action: button.dataset.act });
      toast(reply.message || "ok");
    } catch (error) {
      toast(error.message);
    }
  });
});

document.querySelectorAll("[data-joint]").forEach((button) => {
  button.addEventListener("click", async () => {
    selected = Number(button.dataset.joint);
    try {
      const reply = await api("/api/calibration", { action: "select", joint: selected });
      toast(reply.message || "axe choisi");
    } catch (error) {
      toast(error.message);
    }
  });
});

async function calibrate(action, extra) {
  try {
    const reply = await api("/api/calibration", Object.assign({ action, joint: selected }, extra || {}));
    toast(reply.message || "ok");
  } catch (error) {
    toast(error.message);
  }
}
$("jog-minus").addEventListener("click", () => calibrate("jog", { us: -10 }));
$("jog-plus").addEventListener("click", () => calibrate("jog", { us: 10 }));
$("cap-origin").addEventListener("click", () => calibrate("origin"));
$("cap-min").addEventListener("click", () => calibrate("min"));
$("cap-max").addEventListener("click", () => calibrate("max"));
$("cap-invert").addEventListener("click", () => calibrate("invert"));
$("cap-done").addEventListener("click", () => calibrate("done"));
$("cap-zone").addEventListener("click", () => calibrate("zone"));

$("joint-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const form = event.target;
  try {
    const reply = await api("/api/joint", {
      joint: selected,
      minPulse: Number(form.minPulse.value),
      neutral: Number(form.neutral.value),
      maxPulse: Number(form.maxPulse.value),
      velocity: Number(form.velocity.value),
      accel: Number(form.accel.value),
    });
    toast(reply.message || "axe enregistré");
  } catch (error) {
    toast(error.message);
  }
});

$("scan").addEventListener("click", async () => {
  try {
    await api("/api/scan");
    await new Promise((resolve) => setTimeout(resolve, 1500));
    const data = await api("/api/scan");
    const list = $("scan-list");
    list.replaceChildren();
    (data.networks || []).forEach((item) => {
      const row = document.createElement("li");
      const button = document.createElement("button");
      button.type = "button";
      button.textContent = `${item.ssid} (${item.rssi} dBm${item.open ? ", ouvert" : ""})`;
      button.addEventListener("click", () => {
        $("wifi-form").ssid.value = item.ssid;
      });
      row.append(button);
      list.append(row);
    });
  } catch (error) {
    toast(error.message);
  }
});

$("wifi-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const form = event.target;
  try {
    const reply = await api("/api/wifi", { ssid: form.ssid.value, password: form.password.value });
    form.password.value = "";
    toast(reply.message || "réseau enregistré");
  } catch (error) {
    toast(error.message);
  }
});

$("use-sim").addEventListener("change", draw);
const canvas = $("stage");
canvas.addEventListener("pointerdown", (event) => {
  drag = { x: event.clientX, y: event.clientY, yaw: camera.yaw, pitch: camera.pitch };
});
window.addEventListener("pointermove", (event) => {
  if (!drag) return;
  camera.yaw = drag.yaw + (event.clientX - drag.x) * 0.01;
  camera.pitch = Math.max(-1.2, Math.min(1.2, drag.pitch + (event.clientY - drag.y) * 0.01));
  draw();
});
window.addEventListener("pointerup", () => { drag = null; });
canvas.addEventListener("wheel", (event) => {
  event.preventDefault();
  camera.distance = Math.max(120, Math.min(500, camera.distance + event.deltaY * 0.2));
  draw();
}, { passive: false });

boot();
