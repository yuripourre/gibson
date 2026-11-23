"use strict";
const $ = (id) => document.getElementById(id);
const views = ["login", "home", "screen", "winview"];
let term = null, fit = null, socket = null, ctrl = false, timer = null, shotTimer = null, shotUrl = null, shotSeq = "0", shotId = null;

function show(name, title) {
  for (const v of views) $(v).hidden = v !== name;
  $("back").hidden = name !== "screen" && name !== "winview";
  $("title").textContent = title || "Gibson terminals";
}

function fill(ul, entries, empty) {
  ul.textContent = "";
  if (!entries.length) {
    const li = document.createElement("li");
    li.className = "none";
    li.textContent = empty;
    ul.appendChild(li);
  }
  for (const e of entries) {
    const li = document.createElement("li");
    const b = document.createElement("button");
    b.textContent = e.label;
    const small = document.createElement("small");
    small.textContent = e.detail;
    b.appendChild(small);
    b.onclick = e.open;
    li.appendChild(b);
    ul.appendChild(li);
  }
}

async function loadSessions() {
  const [reply, winReply] = await Promise.all([
    fetch("/api/sessions", { credentials: "same-origin" }),
    fetch("/api/windows", { credentials: "same-origin" }),
  ]);
  if (reply.status === 401) { show("login"); return; }
  const list = (await reply.json()).sessions;
  const wins = winReply.ok ? (await winReply.json()).windows : [];
  fill($("windows"), wins.map((w) => ({
    label: w.title || "Terminal",
    detail: w.app,
    open: () => openWindow(w.id, w.title || "Terminal"),
  })), "No terminal windows are open on this computer.");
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
  enter("screen");
  show("screen", label);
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
  enter("winview");
  shotId = id; shotSeq = "0";
  $("shot").hidden = true;
  $("shotWait").hidden = false;
  show("winview", title);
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
  closeShot();
  if (socket) { socket.onclose = null; socket.close(); socket = null; }
  if (term) { term.dispose(); term = null; }
}

function setCtrl(on) { ctrl = on; $("ctrl").setAttribute("aria-pressed", String(on)); }

window.addEventListener("resize", () => { if (fit) fit.fit(); });
if (window.visualViewport) window.visualViewport.addEventListener("resize", () => { if (fit) fit.fit(); });
$("back").onclick = () => { if (history.state && history.state.view) history.back(); else leave(); };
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
start().catch(() => { $("state").textContent = "offline"; });
