"use strict";
const $ = (id) => document.getElementById(id);
const views = ["login", "home", "screen", "winview"];
const HomePreviewMs = 1000;
const HomeTabKey = "home";
let term = null, fit = null, socket = null, ctrl = false, timer = null, shotTimer = null, shotUrl = null, shotSeq = "0", shotId = null;
let selectedJobKey = HomeTabKey;
let lastPeers = [];
let extraTab = null;
const previews = new Map();

function show(name) {
  for (const v of views) $(v).hidden = v !== name;
  $("chrome").hidden = name === "login";
}

function formatSize(bytes) {
  const units = ["bytes", "kB", "MB", "GB", "TB"];
  let n = bytes;
  let unit = 0;
  while (n >= 1000 && unit < 4) {
    n /= 1000;
    unit += 1;
  }
  if (unit === 0) return Math.round(n) + " bytes";
  return (n < 10 ? n.toFixed(1) : String(Math.round(n))) + " " + units[unit];
}

function formatDuration(seconds) {
  const s = Math.floor(seconds);
  if (s < 60) return s + "s";
  if (s < 3600) return Math.floor(s / 60) + "m";
  return Math.floor(s / 3600) + "h " + Math.floor((s % 3600) / 60) + "m";
}

function gpuTitle(gpus, index) {
  const name = gpus[index].name;
  if (!name) return gpus.length > 1 ? "Video " + (index + 1) : "Video";
  let same = 0;
  let place = 0;
  for (let i = 0; i < gpus.length; i += 1) {
    if (gpus[i].name === name) {
      same += 1;
      if (i <= index) place = same;
    }
  }
  return same > 1 ? name + " (" + place + ")" : name;
}

function jobKey(peer, job, waiting) {
  if (waiting) return peer.fingerprint + "|w|" + (waiting.id || waiting.label);
  return peer.fingerprint + "|r|" + (job.id || job.label + "|" + (job.worker || ""));
}

function collectJobs(peers) {
  const list = [];
  for (const peer of peers) {
    for (const job of peer.jobs || []) {
      list.push({ key: jobKey(peer, job), peer, job, waiting: false });
    }
    for (const waiting of peer.waiting || []) {
      list.push({ key: jobKey(peer, null, waiting), peer, job: waiting, waiting: true });
    }
  }
  return list;
}

function fillPeers(peers) {
  const ul = $("peers");
  ul.textContent = "";
  if (!peers.length) {
    const li = document.createElement("li");
    li.className = "none";
    li.textContent = "No paired computers yet.";
    ul.appendChild(li);
    return;
  }
  for (const peer of peers) {
    const li = document.createElement("li");
    const head = document.createElement("div");
    const name = document.createElement("span");
    name.className = "name";
    name.textContent = peer.name || "Computer";
    const state = document.createElement("span");
    state.className = "state";
    state.textContent = peer.state || "";
    head.appendChild(name);
    head.appendChild(state);
    li.appendChild(head);
    const gauges = document.createElement("div");
    gauges.className = "gauges";
    if (peer.statsKnown) {
      let cpu = "CPU " + peer.cpu + "%";
      if (peer.cores > 0) cpu += " of " + peer.cores + " cores";
      gauges.appendChild(Object.assign(document.createElement("span"), { textContent: cpu }));
      gauges.appendChild(Object.assign(document.createElement("span"), {
        textContent: "Memory " + formatSize(peer.memUsed) + " of " + formatSize(peer.memTotal),
      }));
      (peer.gpus || []).forEach((gpu, i) => {
        gauges.appendChild(Object.assign(document.createElement("span"), {
          textContent: gpuTitle(peer.gpus, i) + " " + formatSize(gpu.used) + " of " + formatSize(gpu.total) + (gpu.shared ? " shared" : ""),
        }));
      });
      (peer.disks || []).forEach((disk) => {
        gauges.appendChild(Object.assign(document.createElement("span"), {
          textContent: disk.name + " " + formatSize(disk.used) + " of " + formatSize(disk.total),
        }));
      });
    }
    if (peer.jobsLimit > 0) {
      gauges.appendChild(Object.assign(document.createElement("span"), {
        textContent: "jobs " + peer.jobsRunning + " of " + peer.jobsLimit,
      }));
    }
    if (peer.gpuSlots > 0) {
      gauges.appendChild(Object.assign(document.createElement("span"), {
        textContent: "gpu " + peer.gpuUsed + " of " + peer.gpuSlots,
      }));
    }
    if (gauges.childNodes.length) li.appendChild(gauges);
    const jobs = [...(peer.jobs || []), ...(peer.waiting || []).map((w) => ({ ...w, waiting: true }))];
    if (jobs.length) {
      const list = document.createElement("ul");
      list.className = "peer-jobs narrow-only";
      for (const job of jobs) {
        const item = document.createElement("li");
        const pct = !job.waiting && job.progress != null ? " " + Math.round(job.progress * 100) + "%" : "";
        item.textContent = (job.waiting ? "waiting · " : "") + job.label + pct;
        list.appendChild(item);
      }
      li.appendChild(list);
    }
    ul.appendChild(li);
  }
}

function addTab(tabs, label, selected, onClick) {
  const b = document.createElement("button");
  b.type = "button";
  b.setAttribute("role", "tab");
  b.setAttribute("aria-selected", String(selected));
  b.textContent = label;
  b.onclick = onClick;
  tabs.appendChild(b);
}

function fillJobTabs(peers) {
  lastPeers = peers;
  const jobs = collectJobs(peers);
  const tabs = $("jobtabs");
  tabs.textContent = "";
  const jobKeys = new Set(jobs.map((j) => j.key));
  if (selectedJobKey !== HomeTabKey && !(extraTab && selectedJobKey === extraTab.key) && !jobKeys.has(selectedJobKey)) {
    selectedJobKey = HomeTabKey;
  }
  addTab(tabs, "Home", selectedJobKey === HomeTabKey && !extraTab, () => {
    extraTab = null;
    selectedJobKey = HomeTabKey;
    if (!$("home").hidden) fillJobTabs(lastPeers);
    else leave();
  });
  for (const item of jobs) {
    const pct = !item.waiting && item.job.progress != null ? " " + Math.round(item.job.progress * 100) + "%" : "";
    const label = (item.peer.name || "Computer") + " · " + item.job.label + (item.waiting ? " (waiting)" : pct);
    addTab(tabs, label, !extraTab && item.key === selectedJobKey, () => {
      extraTab = null;
      selectedJobKey = item.key;
      if (!$("home").hidden) fillJobTabs(lastPeers);
      else leave();
    });
  }
  if (extraTab) {
    addTab(tabs, extraTab.label, true, () => {});
  }
  $("home").classList.toggle("job-open", !extraTab && selectedJobKey !== HomeTabKey);
  const selected = jobs.find((j) => j.key === selectedJobKey);
  if (!selected || extraTab || selectedJobKey === HomeTabKey) {
    $("jobtitle").textContent = "Generation jobs";
    $("jobmeta").textContent = jobs.length ? "Pick a tab." : "None running or waiting.";
    $("jobmessage").textContent = "";
    $("joblog").textContent = "";
    return;
  }
  $("jobtitle").textContent = selected.job.label;
  const bits = [selected.peer.name];
  if (selected.waiting) bits.push("waiting");
  else {
    if (selected.job.progress != null) bits.push(Math.round(selected.job.progress * 100) + "%");
    bits.push("running " + formatDuration(selected.job.elapsed || 0));
    if (selected.job.worker) bits.push(selected.job.worker);
    if (selected.job.gpu) bits.push("gpu");
  }
  $("jobmeta").textContent = bits.join(" · ");
  $("jobmessage").textContent = selected.waiting ? "" : (selected.job.message || "");
  $("joblog").textContent = selected.waiting ? "" : (selected.job.lines || []).join("\n");
}

function stopPreviews() {
  for (const p of previews.values()) {
    clearTimeout(p.timer);
    if (p.url) URL.revokeObjectURL(p.url);
  }
  previews.clear();
}

function pollPreview(id) {
  const p = previews.get(id);
  if (!p) return;
  fetch(`/api/window?id=${encodeURIComponent(id)}&since=${p.seq}`, { credentials: "same-origin", cache: "no-store" })
    .then(async (reply) => {
      const cur = previews.get(id);
      if (!cur) return;
      let wait = HomePreviewMs;
      if (reply.status === 200) {
        cur.seq = reply.headers.get("X-Seq") || "0";
        const url = URL.createObjectURL(await reply.blob());
        cur.img.src = url;
        if (cur.url) URL.revokeObjectURL(cur.url);
        cur.url = url;
      } else if (reply.status === 204) {
        wait = 400;
      }
      cur.timer = setTimeout(() => pollPreview(id), wait);
    })
    .catch(() => {
      const cur = previews.get(id);
      if (cur) cur.timer = setTimeout(() => pollPreview(id), 1000);
    });
}

function fillWindows(wins) {
  const box = $("windows");
  const keep = new Set(wins.map((w) => String(w.id)));
  for (const [id, p] of [...previews.entries()]) {
    if (!keep.has(id)) {
      clearTimeout(p.timer);
      if (p.url) URL.revokeObjectURL(p.url);
      previews.delete(id);
    }
  }
  box.textContent = "";
  if (!wins.length) {
    const p = document.createElement("p");
    p.className = "none";
    p.textContent = "No terminal windows are open on this computer.";
    box.appendChild(p);
    return;
  }
  for (const w of wins) {
    const id = String(w.id);
    const b = document.createElement("button");
    const img = document.createElement("img");
    img.alt = w.title || "Terminal";
    const caption = document.createElement("span");
    caption.className = "caption";
    caption.appendChild(document.createTextNode(w.title || "Terminal"));
    const small = document.createElement("small");
    small.textContent = w.app;
    caption.appendChild(small);
    b.appendChild(img);
    b.appendChild(caption);
    b.onclick = () => openWindow(w.id, w.title || "Terminal");
    box.appendChild(b);
    const old = previews.get(id);
    if (old) {
      if (old.url) img.src = old.url;
      old.img = img;
    } else {
      const entry = { img, seq: "0", url: null, timer: null };
      previews.set(id, entry);
      pollPreview(id);
    }
  }
}

async function loadSessions() {
  const [reply, winReply, peerReply] = await Promise.all([
    fetch("/api/sessions", { credentials: "same-origin" }),
    fetch("/api/windows", { credentials: "same-origin" }),
    fetch("/api/peers", { credentials: "same-origin" }),
  ]);
  if (reply.status === 401) { show("login"); return; }
  const list = (await reply.json()).sessions;
  const wins = winReply.ok ? (await winReply.json()).windows : [];
  const peers = peerReply.ok ? (await peerReply.json()).peers || [] : [];
  fillPeers(peers);
  fillJobTabs(peers);
  fillWindows(wins);
  const ul = $("sessions");
  ul.textContent = "";
  for (const s of list) {
    const li = document.createElement("li");
    const b = document.createElement("button");
    const folder = s.path.split("/").filter(Boolean).pop() || "/";
    const label = (s.command || "terminal") + " · " + folder;
    b.textContent = label;
    const small = document.createElement("small");
    small.textContent = s.path + (s.attached ? " · " + s.attached + " viewing" : "");
    b.appendChild(small);
    b.onclick = () => open(s.name, label);
    li.appendChild(b);
    ul.appendChild(li);
  }
  if (!list.length) {
    const li = document.createElement("li");
    li.className = "none";
    li.textContent = "No terminals yet. Open a new one above, or run a command from Gibson while browser terminals are on.";
    ul.appendChild(li);
  }
  show("home");
  clearTimeout(timer);
  timer = setTimeout(() => { if (!$("home").hidden) loadSessions().catch(() => {}); }, 3000);
}

function send(data) {
  if (socket && socket.readyState === 1) socket.send(new TextEncoder().encode(data));
}

// A terminal or window view is a history entry of its own, so Back (the browser's or ours) returns to the list.
function enter(view) {
  if (history.state && history.state.view) history.replaceState({ view }, "");
  else history.pushState({ view }, "");
}

function leave() {
  extraTab = null;
  close();
  $("state").textContent = "";
  loadSessions().catch(() => { $("state").textContent = "offline"; });
}

async function newTerminal() {
  const button = $("newTerm");
  button.disabled = true;
  $("newError").hidden = true;
  try {
    const reply = await fetch("/api/new-session", { method: "POST", credentials: "same-origin" });
    if (reply.status === 401) { show("login"); return; }
    if (!reply.ok) throw new Error();
    open((await reply.json()).name, "New terminal");
  } catch (e) {
    $("newError").textContent = "Could not open a terminal on this computer.";
    $("newError").hidden = false;
  } finally {
    button.disabled = false;
  }
}

function open(name, label) {
  clearTimeout(timer);
  close();
  extraTab = { key: "term:" + name, label };
  fillJobTabs(lastPeers);
  enter("screen");
  show("screen");
  term = new Terminal({ cursorBlink: true, fontSize: 15, scrollback: 5000, theme: { background: "#000000" } });
  fit = new FitAddon.FitAddon();
  term.loadAddon(fit);
  term.open($("term"));
  fit.fit();
  const scheme = location.protocol === "https:" ? "wss" : "ws";
  socket = new WebSocket(`${scheme}://${location.host}/ws?session=${encodeURIComponent(name)}&cols=${term.cols}&rows=${term.rows}`);
  socket.binaryType = "arraybuffer";
  $("state").textContent = "connecting";
  socket.onopen = () => { $("state").textContent = "live"; term.focus(); };
  socket.onmessage = (e) => term.write(new Uint8Array(e.data));
  socket.onclose = () => { $("state").textContent = "closed"; };
  term.onData((d) => {
    if (ctrl && d.length === 1) {
      const c = d.toUpperCase().charCodeAt(0);
      if (c >= 64 && c <= 95) d = String.fromCharCode(c - 64);
      setCtrl(false);
    }
    send(d);
  });
  term.onResize(({ cols, rows }) => {
    if (socket && socket.readyState === 1) socket.send(`r${cols},${rows}`);
  });
}

// A terminal window's picture, polled: a 204 means no picture yet, a 304 that nothing changed.
function openWindow(id, title) {
  clearTimeout(timer);
  close();
  extraTab = { key: "win:" + id, label: title };
  fillJobTabs(lastPeers);
  enter("winview");
  shotId = id; shotSeq = "0";
  $("shot").hidden = true;
  $("shotWait").hidden = false;
  show("winview");
  $("state").textContent = "view only";
  pollShot(id);
}

async function pollShot(id) {
  if (shotId !== id) return;
  let wait = 250;
  try {
    const reply = await fetch(`/api/window?id=${encodeURIComponent(id)}&since=${shotSeq}`, { credentials: "same-origin", cache: "no-store" });
    if (reply.status === 200) {
      shotSeq = reply.headers.get("X-Seq") || "0";
      const url = URL.createObjectURL(await reply.blob());
      const img = $("shot");
      img.src = url;
      if (shotUrl) URL.revokeObjectURL(shotUrl);
      shotUrl = url;
      img.hidden = false;
      $("shotWait").hidden = true;
    } else if (reply.status === 204) {
      wait = 400;
    } else if (reply.status === 401) {
      show("login"); return;
    }
  } catch (e) { wait = 1000; }
  if (shotId === id) shotTimer = setTimeout(() => pollShot(id), wait);
}

function closeShot() {
  shotId = null;
  clearTimeout(shotTimer);
  if (shotUrl) { URL.revokeObjectURL(shotUrl); shotUrl = null; }
}

function close() {
  stopPreviews();
  closeShot();
  if (socket) { socket.onclose = null; socket.close(); socket = null; }
  if (term) { term.dispose(); term = null; }
}

function setCtrl(on) { ctrl = on; $("ctrl").setAttribute("aria-pressed", String(on)); }

window.addEventListener("resize", () => { if (fit) fit.fit(); });
if (window.visualViewport) window.visualViewport.addEventListener("resize", () => { if (fit) fit.fit(); });
window.addEventListener("popstate", () => { if (!$("screen").hidden || !$("winview").hidden) leave(); });
$("newTerm").onclick = newTerminal;
$("fit").onclick = () => {
  const full = $("shotbox").classList.toggle("full");
  $("fit").setAttribute("aria-pressed", String(!full));
  $("fit").textContent = full ? "100%" : "Fit";
};
$("ctrl").onclick = () => { setCtrl(!ctrl); if (term) term.focus(); };
document.querySelectorAll("#keys [data-send]").forEach((b) => {
  b.onclick = () => { send(b.dataset.send); if (term) term.focus(); };
});
$("login").onsubmit = async (e) => {
  e.preventDefault();
  const reply = await fetch("/api/login", {
    method: "POST", credentials: "same-origin",
    headers: { "Content-Type": "application/x-www-form-urlencoded" },
    body: "pin=" + encodeURIComponent($("pin").value),
  });
  if (reply.ok) { $("loginError").textContent = ""; $("pin").value = ""; loadSessions(); }
  else $("loginError").textContent = reply.status === 429 ? "Too many tries. Wait a few minutes." : "Wrong PIN.";
};
async function start() {
  // The QR code opens /#<key> (40 digits; an older Gibson's, the 8-digit PIN):
  // sign in with it, then drop it from the address bar.
  const pin = location.hash.slice(1);
  if (/^(\d{8}|\d{40})$/.test(pin)) {
    history.replaceState(null, "", location.pathname);
    await fetch("/api/login", {
      method: "POST", credentials: "same-origin",
      headers: { "Content-Type": "application/x-www-form-urlencoded" },
      body: "pin=" + pin,
    });
  }
  await loadSessions();
}
start().catch(() => { $("chrome").hidden = false; $("state").textContent = "offline"; });
