"use strict";
const $ = (id) => document.getElementById(id);
const views = ["login", "home", "screen", "winview"];
const HomePreviewMs = 1000;
const HomeTabKey = "home";
let timer = null, outputName = null, outputTimer = null, shotTimer = null, shotUrl = null, shotSeq = "0", shotId = null;
let selectedJobKey = HomeTabKey;
let lastPeers = [];
let extraTab = null;
let filesPath = "";
const previews = new Map();
const peerOpen = {};

function show(name) {
  for (const v of views) $(v).hidden = v !== name;
  $("chrome").hidden = name === "login";
  $("dock").hidden = name === "login" || name === "screen" || name === "winview";
}

function setPane(name) {
  $("home").dataset.pane = name;
  document.querySelectorAll("#dock button").forEach((b) => {
    if (b.dataset.pane === name) b.setAttribute("aria-current", "page");
    else b.removeAttribute("aria-current");
  });
}

function el(tag, cls, text) {
  const n = document.createElement(tag);
  if (cls) n.className = cls;
  if (text != null) n.textContent = text;
  return n;
}

function usedPct(used, total) {
  return total > 0 ? Math.min(100, Math.round((used / total) * 100)) : 0;
}

function bar(pct, kind) {
  const wrap = el("div", "bar");
  const fill = el("span", kind);
  fill.style.width = pct + "%";
  wrap.appendChild(fill);
  return wrap;
}

function peerOnline(peer) {
  const s = peer.state || "";
  return peer.self || s === "Online" || s === "Connecting";
}

function statusText(peer) {
  const s = peer.state || "";
  if (peer.self || s === "Online") return "Online";
  if (s === "(not reachable)") return "Not reachable";
  if (s === "(turned off)") return "Turned off";
  if (s === "(heard, but ssh cannot log in)") return "Cannot log in";
  return s.replace(/^\(|\)$/g, "");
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

function jobProgressPct(job, waiting) {
  if (waiting || job.progress == null || job.progress < 0) return null;
  return Math.min(100, Math.max(0, Math.round(job.progress * 100)));
}

function fillJobBoard(peers) {
  const board = $("jobboard");
  board.textContent = "";
  let any = false;
  for (const peer of peers) {
    const active = peer.jobs || [];
    const queue = peer.waiting || [];
    if (!active.length && !queue.length) continue;
    any = true;
    const card = el("section", "peer-jobs-card");
    const head = el("div", "peer-head");
    head.appendChild(el("span", "name", peer.name || "Computer"));
    if (peer.self) head.appendChild(el("span", "badge self", "This computer"));
    const counts = [];
    if (active.length) counts.push(active.length + " active");
    if (queue.length) counts.push(queue.length + " queued");
    head.appendChild(el("span", "counts", counts.join(" · ")));
    card.appendChild(head);
    if (active.length) {
      card.appendChild(el("h3", "", "Active"));
      const list = el("ul", "job-list");
      for (const job of active) {
        list.appendChild(jobRow(peer, job, false));
      }
      card.appendChild(list);
    }
    if (queue.length) {
      card.appendChild(el("h3", "", "Queue"));
      const list = el("ul", "job-list");
      for (const waiting of queue) {
        list.appendChild(jobRow(peer, waiting, true));
      }
      card.appendChild(list);
    }
    board.appendChild(card);
  }
  if (!any) board.appendChild(el("p", "none", "No jobs running or waiting."));
}

function jobRow(peer, job, waiting) {
  const key = jobKey(peer, waiting ? null : job, waiting ? job : null);
  const li = document.createElement("li");
  li.className = "job" + (waiting ? " waiting" : " active") + (key === selectedJobKey ? " selected" : "");
  const btn = document.createElement("button");
  btn.type = "button";
  btn.className = "job-btn";
  btn.dataset.jobKey = key;
  const top = el("div", "job-top");
  top.appendChild(el("span", "label", job.label || "Job"));
  const pct = jobProgressPct(job, waiting);
  const right = waiting ? "Queued" : (pct != null ? pct + "%" : (job.message || "Working"));
  top.appendChild(el("span", "pct", right));
  btn.appendChild(top);
  if (!waiting && job.message && pct != null) btn.appendChild(el("div", "job-msg", job.message));
  const kind = waiting ? "ok" : (pct == null ? "indeterminate" : (pct >= 70 ? "hot" : "load"));
  btn.appendChild(bar(pct == null ? (waiting ? 0 : 15) : pct, kind));
  if (!waiting && job.elapsed) btn.appendChild(el("div", "job-meta", formatDuration(job.elapsed) + (job.worker ? " · " + job.worker : "") + (job.gpu ? " · gpu" : "")));
  else if (waiting && (job.gpu || job.core)) {
    const needs = [];
    if (job.gpu) needs.push("gpu");
    if (job.core) needs.push("core");
    btn.appendChild(el("div", "job-meta", needs.join(" · ")));
  }
  btn.onclick = () => {
    extraTab = null;
    selectedJobKey = key;
    setPane("jobs");
    fillJobTabs(lastPeers);
  };
  li.appendChild(btn);
  return li;
}

function joinPath(base, name) {
  return base ? base + "/" + name : name;
}

function fillFilesCrumb(path) {
  const nav = $("filesCrumb");
  nav.textContent = "";
  const parts = [{ label: "Shared", path: "" }];
  for (const segment of path.split("/").filter(Boolean)) {
    parts.push({ label: segment, path: joinPath(parts[parts.length - 1].path, segment) });
  }
  parts.forEach((part, i) => {
    if (i > 0) nav.appendChild(el("span", "sep", "/"));
    const b = document.createElement("button");
    b.type = "button";
    b.textContent = part.label;
    b.onclick = () => loadFiles(part.path);
    nav.appendChild(b);
  });
}

const ImageName = /\.(avif|bmp|gif|jpe?g|png|svg|webp)$/i;
let previewImages = [], previewIndex = 0;

function fileUrl(path) {
  return "/api/file?path=" + encodeURIComponent(path);
}

function fileIcon(directory) {
  const span = el("span", "icon");
  span.innerHTML = directory
    ? '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M3 6a1 1 0 0 1 1-1h5l2 2h9a1 1 0 0 1 1 1v10a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1z"/></svg>'
    : '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M6 3h8l5 5v12a1 1 0 0 1-1 1H6a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1zM14 3v5h5"/></svg>';
  return span;
}

function fileTile(entry, path, imageIndex) {
  const li = el("li", entry.directory ? "dir" : "file");
  const btn = document.createElement("button");
  btn.type = "button";
  btn.title = entry.name;
  const thumb = el("span", "thumb");
  if (imageIndex >= 0) {
    const img = document.createElement("img");
    img.loading = "lazy";
    img.decoding = "async";
    img.alt = "";
    img.onerror = () => img.replaceWith(fileIcon(false));
    img.src = fileUrl(path);
    thumb.appendChild(img);
  } else {
    thumb.appendChild(fileIcon(entry.directory));
  }
  btn.appendChild(thumb);
  btn.appendChild(el("span", "name", entry.name));
  btn.appendChild(el("span", "meta", entry.directory ? "folder" : formatSize(entry.size || 0)));
  if (entry.directory) btn.onclick = () => loadFiles(path);
  else if (imageIndex >= 0) btn.onclick = () => openPreview(imageIndex);
  else btn.onclick = () => { window.location.href = fileUrl(path); };
  li.appendChild(btn);
  return li;
}

function showPreview(index) {
  previewIndex = (index + previewImages.length) % previewImages.length;
  const image = previewImages[previewIndex];
  $("previewImage").src = fileUrl(image.path);
  $("previewImage").alt = image.name;
  $("previewName").textContent = image.name;
  $("previewSave").href = fileUrl(image.path);
  $("previewPrev").hidden = $("previewNext").hidden = previewImages.length < 2;
}

// A history entry of its own, so Back closes the preview.
function openPreview(index) {
  showPreview(index);
  history.pushState({ view: "preview" }, "");
  $("preview").showModal();
}

function filesFailed() {
  $("filesList").textContent = "";
  $("filesError").hidden = false;
  $("filesError").textContent = "Cannot list that folder.";
}

async function loadFiles(path) {
  filesPath = path;
  $("filesError").hidden = true;
  fillFilesCrumb(path);
  const list = $("filesList");
  list.textContent = "";
  list.appendChild(el("li", "none", "Loading…"));
  try {
    const reply = await fetch("/api/files?path=" + encodeURIComponent(path), { credentials: "same-origin", cache: "no-store" });
    if (reply.status === 401) { show("login"); return; }
    if (filesPath !== path) return;
    if (!reply.ok) { filesFailed(); return; }
    const entries = (await reply.json()).entries || [];
    if (filesPath !== path) return;
    entries.sort((a, b) => (b.directory - a.directory) || a.name.localeCompare(b.name));
    list.textContent = "";
    if (!entries.length) {
      list.appendChild(el("li", "none", "Empty folder."));
      return;
    }
    previewImages = [];
    for (const entry of entries) {
      const full = joinPath(path, entry.name);
      let imageIndex = -1;
      if (!entry.directory && ImageName.test(entry.name)) {
        imageIndex = previewImages.push({ name: entry.name, path: full }) - 1;
      }
      list.appendChild(fileTile(entry, full, imageIndex));
    }
  } catch (err) {
    filesFailed();
  }
}

function fillPeerDetails(details, peer) {
  details.textContent = "";
  if (peer.statsKnown || peer.jobsLimit > 0) {
    const cpu = el("div", "block");
    cpu.appendChild(el("h3", "", "Processor & workload"));
    const cpuRow = el("div", "metric");
    cpuRow.appendChild(el("span", "label", peer.cores > 0 ? "CPU (" + peer.cores + " cores)" : "CPU"));
    cpuRow.appendChild(el("span", "value", peer.statsKnown ? peer.cpu + "% Load" : "—"));
    cpu.appendChild(cpuRow);
    if (peer.statsKnown) cpu.appendChild(bar(peer.cpu, "load"));
    if (peer.jobsLimit > 0) {
      const jobsRow = el("div", "metric jobs");
      jobsRow.appendChild(el("span", "label", "Jobs"));
      jobsRow.appendChild(el("span", "value", peer.jobsRunning + " of " + peer.jobsLimit));
      cpu.appendChild(jobsRow);
    }
    details.appendChild(cpu);
  }
  if (!peer.statsKnown) return;
  const mem = el("div", "block");
  mem.appendChild(el("h3", "", "Memory"));
  const memPct = usedPct(peer.memUsed, peer.memTotal);
  const memRow = el("div", "metric");
  memRow.appendChild(el("span", "label", "System Memory"));
  memRow.appendChild(el("span", "value", formatSize(peer.memUsed) + " / " + formatSize(peer.memTotal) + " used (" + memPct + "%)"));
  mem.appendChild(memRow);
  mem.appendChild(bar(memPct, "mem"));
  details.appendChild(mem);
  if ((peer.gpus || []).length) {
    const gpus = el("div", "block");
    gpus.appendChild(el("h3", "", "Graphics / GPU"));
    peer.gpus.forEach((gpu, i) => {
      const pct = usedPct(gpu.used, gpu.total);
      const row = el("div", "gpu");
      row.appendChild(el("span", "", gpuTitle(peer.gpus, i)));
      row.appendChild(el("span", "kind", formatSize(gpu.used) + " / " + formatSize(gpu.total) + (gpu.shared ? " Shared" : " VRAM")));
      gpus.appendChild(row);
      gpus.appendChild(bar(pct, pct >= 70 ? "hot" : "vram"));
    });
    details.appendChild(gpus);
  }
  if ((peer.disks || []).length) {
    const disks = el("div", "block");
    disks.appendChild(el("h3", "", "Storage"));
    peer.disks.forEach((disk) => {
      const pct = usedPct(disk.used, disk.total);
      const row = el("div", "disk-row");
      row.appendChild(el("span", "path", disk.name));
      row.appendChild(el("span", "", formatSize(disk.used) + " / " + formatSize(disk.total) + (pct >= 90 ? " (" + pct + "% full)" : " (" + pct + "%)")));
      disks.appendChild(row);
      disks.appendChild(bar(pct, pct >= 70 ? "hot" : "ok"));
    });
    details.appendChild(disks);
  }
}

function fillPeers(peers) {
  const ul = $("peers");
  if (!peers.length) {
    ul.textContent = "";
    ul.appendChild(el("li", "none", "No paired computers yet."));
    return;
  }
  ul.querySelectorAll("li.none").forEach((n) => n.remove());
  const seen = new Set();
  for (const peer of peers) {
    const online = peerOnline(peer);
    const key = peer.fingerprint || peer.name || "";
    seen.add(key);
    if (peerOpen[key] === undefined) peerOpen[key] = online;
    const open = peerOpen[key];
    let li = ul.querySelector('li[data-peer="' + key.replace(/"/g, "") + '"]');
    if (!li) {
      li = el("li", "card");
      li.dataset.peer = key;
      const head = document.createElement("button");
      head.type = "button";
      head.className = "head";
      head.dataset.togglePeer = key;
      li.appendChild(head);
      li.appendChild(el("div", "details"));
      ul.appendChild(li);
    }
    li.classList.toggle("compact", !open);
    const head = li.querySelector(".head");
    head.setAttribute("aria-expanded", String(open));
    head.textContent = "";
    const titles = el("div", "titles");
    titles.appendChild(el("span", "name", peer.name || "Computer"));
    const badge = el("span", "badge " + (online ? "up" : "down") + (peer.self ? " self" : ""));
    badge.appendChild(document.createTextNode(peer.self ? "This computer" : statusText(peer)));
    badge.appendChild(el("span", "lamp " + (online ? "up" : "down")));
    titles.appendChild(badge);
    head.appendChild(titles);
    fillPeerDetails(li.querySelector(".details"), peer);
  }
  for (const li of [...ul.querySelectorAll("li.card")]) {
    if (!seen.has(li.dataset.peer)) li.remove();
  }
}

function addTab(tabs, label, selected, onClick, live) {
  const b = document.createElement("button");
  b.type = "button";
  b.setAttribute("role", "tab");
  b.setAttribute("aria-selected", String(selected));
  if (live) b.appendChild(el("span", "dot"));
  b.appendChild(document.createTextNode(label));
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
    setPane("home");
    if (!$("home").hidden) fillJobTabs(lastPeers);
    else leave();
  });
  for (const item of jobs) {
    const pct = !item.waiting && item.job.progress != null ? Math.round(item.job.progress * 100) + "%" : "";
    const msg = !item.waiting && item.job.message ? " - " + item.job.message : "";
    const label = item.job.label + " on " + (item.peer.name || "computer") + msg + (pct ? " " + pct : "") + (item.waiting ? " (waiting)" : "");
    addTab(tabs, label, !extraTab && item.key === selectedJobKey, () => {
      extraTab = null;
      selectedJobKey = item.key;
      setPane("jobs");
      if (!$("home").hidden) fillJobTabs(lastPeers);
      else leave();
    }, !item.waiting);
  }
  if (extraTab) {
    addTab(tabs, extraTab.label, true, () => {});
  }
  fillJobBoard(peers);
  const selected = jobs.find((j) => j.key === selectedJobKey);
  const panel = $("jobpanel");
  if (!selected || extraTab || selectedJobKey === HomeTabKey) {
    panel.hidden = true;
    $("jobtitle").textContent = "Job";
    $("jobmeta").textContent = "";
    $("jobmessage").textContent = "";
    $("joblog").textContent = "";
    return;
  }
  panel.hidden = false;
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
    const chrome = el("span", "chrome");
    chrome.appendChild(el("i", ""));
    chrome.appendChild(el("i", ""));
    chrome.appendChild(el("i", ""));
    chrome.appendChild(document.createTextNode(w.title || "Terminal"));
    const img = document.createElement("img");
    img.alt = w.title || "Terminal";
    b.appendChild(chrome);
    b.appendChild(img);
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
    li.textContent = "No commands yet. Run one from Gibson while browser terminals are on.";
    ul.appendChild(li);
  }
  show("home");
  if (!$("home").dataset.pane) setPane("home");
  else setPane($("home").dataset.pane);
  clearTimeout(timer);
  timer = setTimeout(() => { if (!$("home").hidden) loadSessions().catch(() => {}); }, 3000);
}

// A terminal or window view is a history entry of its own, so Back (the browser's or ours) returns to the list.
function enter(view) {
  if (history.state && history.state.view) history.replaceState({ view }, "");
  else history.pushState({ view }, "");
}

function leave() {
  extraTab = null;
  selectedJobKey = HomeTabKey;
  setPane("home");
  close();
  $("state").textContent = "";
  loadSessions().catch(() => { $("state").textContent = "offline"; });
}

function open(name, label) {
  clearTimeout(timer);
  close();
  extraTab = { key: "term:" + name, label };
  fillJobTabs(lastPeers);
  enter("screen");
  show("screen");
  outputName = name;
  $("term").textContent = "";
  $("state").textContent = "view only";
  pollOutput(name);
}

// A command's output, polled. It follows the end unless scrolled up.
async function pollOutput(name) {
  if (outputName !== name) return;
  let wait = 1000;
  try {
    const reply = await fetch(`/api/session?name=${encodeURIComponent(name)}`, { credentials: "same-origin", cache: "no-store" });
    if (reply.status === 401) { show("login"); return; }
    if (reply.status === 404) { $("state").textContent = "closed"; return; }
    if (reply.ok) {
      const text = (await reply.text()).replace(/\n+$/, "");
      if (outputName !== name) return;
      const box = $("term");
      const atEnd = box.scrollHeight - box.scrollTop - box.clientHeight < 8;
      if (box.textContent !== text) {
        box.textContent = text;
        if (atEnd) box.scrollTop = box.scrollHeight;
      }
      $("state").textContent = "view only";
    }
  } catch (e) { $("state").textContent = "offline"; }
  if (outputName === name) outputTimer = setTimeout(() => pollOutput(name), wait);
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
  outputName = null;
  clearTimeout(outputTimer);
}

function pinShell() {
  const vv = window.visualViewport;
  if (!vv) return;
  document.documentElement.style.setProperty("--app-top", vv.offsetTop + "px");
  document.documentElement.style.setProperty("--app-height", vv.height + "px");
}
pinShell();
window.addEventListener("resize", pinShell);
if (window.visualViewport) {
  window.visualViewport.addEventListener("resize", pinShell);
  window.visualViewport.addEventListener("scroll", pinShell);
}
$("previewClose").onclick = () => $("preview").close();
$("previewPrev").onclick = () => showPreview(previewIndex - 1);
$("previewNext").onclick = () => showPreview(previewIndex + 1);
$("preview").addEventListener("keydown", (e) => {
  if (previewImages.length < 2) return;
  if (e.key === "ArrowLeft") showPreview(previewIndex - 1);
  if (e.key === "ArrowRight") showPreview(previewIndex + 1);
});
// Closed by the button or Escape: drop the preview's history entry too.
$("preview").addEventListener("close", () => {
  $("previewImage").removeAttribute("src");
  if (history.state && history.state.view === "preview") history.back();
});
window.addEventListener("popstate", () => {
  if ($("preview").open) $("preview").close();
  if (!$("screen").hidden || !$("winview").hidden ) leave();
});
$("peers").addEventListener("pointerdown", (e) => {
  if (e.target.closest("button") && !e.target.closest("[data-toggle-peer]")) return;
  const head = e.target.closest("[data-toggle-peer]");
  if (!head || !$("peers").contains(head)) return;
  e.preventDefault();
  const key = head.dataset.togglePeer;
  peerOpen[key] = !peerOpen[key];
  const li = head.closest("li");
  li.classList.toggle("compact", !peerOpen[key]);
  head.setAttribute("aria-expanded", String(peerOpen[key]));
});
document.querySelectorAll("#dock button").forEach((b) => {
  b.onclick = () => {
    const pane = b.dataset.pane;
    if (pane === "home" || pane === "nodes") {
      selectedJobKey = HomeTabKey;
      extraTab = null;
    }
    setPane(pane);
    if (pane === "files") loadFiles(filesPath);
    fillJobTabs(lastPeers);
  };
});
$("fit").onclick = () => {
  const full = $("shotbox").classList.toggle("full");
  $("fit").setAttribute("aria-pressed", String(!full));
  $("fit").textContent = full ? "100%" : "Fit";
};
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
