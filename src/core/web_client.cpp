#include "web_client.hpp"

namespace stellar {

// Everything the agents wrote is untrusted: the page builds the DOM with textContent, and its one
// bit of formatting (`code`, **bold**, line breaks) runs on text that is escaped first.
const std::string& web_client_page() {
    static const std::string page = R"STELLAR(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="color-scheme" content="dark light">
<title>Stellar</title>
<style>
  :root {
    --ground: #0b0f0d; --panel: #121815; --card: #18201c; --line: #26302b; --text: #e8ece9;
    --muted: #9aa59f; --accent: #65c18c; --accent-ink: #08140d; --danger: #f07575; --radius: 10px;
    font: 15px/1.45 system-ui, -apple-system, "Segoe UI", sans-serif; color-scheme: dark;
  }
  @media (prefers-color-scheme: light) {
    :root { --ground: #f5f7f6; --panel: #ffffff; --card: #eef2f0; --line: #d9e0dc; --text: #131714;
            --muted: #5f6b64; --accent: #2f8f5b; --accent-ink: #ffffff; --danger: #c43d3d; color-scheme: light; }
  }
  * { box-sizing: border-box; }
  body { margin: 0; background: var(--ground); color: var(--text); min-height: 100vh; }
  header { position: sticky; top: 0; z-index: 2; display: flex; align-items: center; gap: 8px;
           padding: calc(10px + env(safe-area-inset-top)) 16px 10px; background: var(--panel); border-bottom: 1px solid var(--line); }
  header h1 { font-size: 15px; font-weight: 600; margin: 0; flex: 1; letter-spacing: .02em; }
  header .state { font-size: 12px; color: var(--muted); }
  nav { display: flex; gap: 4px; padding: 8px 16px; background: var(--panel); border-bottom: 1px solid var(--line); }
  main { padding: 16px; padding-bottom: calc(120px + env(safe-area-inset-bottom)); max-width: 820px; margin: 0 auto; }
  button { font: inherit; height: 30px; padding: 0 12px; border-radius: 8px; border: 1px solid var(--line);
           background: var(--card); color: var(--text); cursor: pointer; }
  button.primary { background: var(--accent); color: var(--accent-ink); border-color: var(--accent); }
  button.danger { color: var(--danger); }
  button.flat { background: transparent; border-color: transparent; }
  button.tab[aria-selected="true"] { background: var(--card); border-color: var(--line); }
  button:disabled { opacity: .45; cursor: default; }
  .section { font: 11px ui-monospace, monospace; color: var(--muted); letter-spacing: .06em; margin: 20px 0 8px; }
  .row { display: flex; align-items: center; gap: 8px; width: 100%; min-height: 44px; padding: 0 12px; margin: 2px 0;
         background: transparent; border: 0; border-radius: var(--radius); text-align: left; }
  .row:hover, .row.on { background: var(--card); }
  .row .title { flex: 1; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .row .detail { font-size: 12px; color: var(--muted); }
  .muted { color: var(--muted); font-size: 13px; }
  .msg { margin: 12px 0; white-space: pre-wrap; word-wrap: break-word; }
  .msg.you { margin-left: auto; max-width: 85%; width: fit-content; background: var(--card); border: 1px solid var(--line);
             border-radius: var(--radius); padding: 10px 12px; }
  .msg .who { display: block; font-size: 10px; letter-spacing: .06em; color: var(--muted); margin-bottom: 4px; }
  .msg.error .who { color: var(--danger); }
  code { font: 13px ui-monospace, monospace; background: var(--card); padding: 1px 4px; border-radius: 4px; }
  .card { background: var(--panel); border: 1px solid var(--line); border-radius: var(--radius); padding: 12px; margin: 8px 0; }
  .card .head { display: flex; gap: 8px; align-items: baseline; }
  .card .head .grow { flex: 1; }
  .dot { width: 8px; height: 8px; border-radius: 4px; display: inline-block; background: var(--muted); flex: none; align-self: center; }
  .dot.running, .dot.waiting { background: var(--accent); } .dot.succeeded { background: var(--accent); opacity: .6; }
  .dot.failed, .dot.stopped { background: var(--danger); }
  .gate { border-color: var(--accent); }
  pre.file { font: 12px/1.5 ui-monospace, monospace; background: var(--panel); border: 1px solid var(--line); border-radius: var(--radius);
             padding: 12px; overflow-x: auto; white-space: pre; }
  .actions { display: flex; gap: 8px; justify-content: flex-end; margin-top: 10px; }
  footer { position: fixed; left: 0; right: 0; bottom: 0; background: var(--panel); border-top: 1px solid var(--line);
           padding: 10px 16px calc(10px + env(safe-area-inset-bottom)); }
  footer .inner { max-width: 820px; margin: 0 auto; display: flex; gap: 8px; align-items: flex-end; }
  textarea, input { font: inherit; color: var(--text); background: var(--card); border: 1px solid var(--line);
                    border-radius: var(--radius); padding: 8px 10px; width: 100%; }
  textarea { resize: none; min-height: 40px; max-height: 160px; flex: 1; width: auto; min-width: 0; }
  footer button { flex: none; height: 40px; }
  footer .stack { flex: 1; min-width: 0; display: flex; flex-direction: column; gap: 6px; }
  footer .pickers { display: flex; gap: 6px; }
  select { font: 13px system-ui, sans-serif; height: 28px; color: var(--text); background: var(--card); border: 1px solid var(--line); border-radius: 8px; padding: 0 6px; }
  .toast { cursor: pointer; }
  html, body { overflow-x: hidden; }
  .banner { padding: 8px 16px; font-size: 13px; background: var(--card); border-bottom: 1px solid var(--line); }
  .banner.error { color: var(--danger); }
  .toast { position: fixed; left: 50%; transform: translateX(-50%); bottom: calc(90px + env(safe-area-inset-bottom)); background: var(--card);
           border: 1px solid var(--line); border-radius: var(--radius); padding: 10px 14px; max-width: 90vw; font-size: 13px; }
  [hidden] { display: none !important; }
</style>
</head>
<body>
<header><h1 id="server">Stellar</h1><span class="state" id="state">Connecting…</span></header>
<div class="banner" id="banner" hidden></div>
<nav><button class="tab flat" id="tab-chats" aria-selected="true">Chats</button><button class="tab flat" id="tab-missions" aria-selected="false">Missions</button><button class="tab flat" id="tab-files" aria-selected="false">Files</button></nav>
<main id="main"></main>
<footer id="composer" hidden>
  <div class="inner">
    <div class="stack">
      <textarea id="prompt" rows="1" placeholder="Ask the agent on the server" aria-label="Prompt"></textarea>
      <div class="pickers">
        <select id="harness" aria-label="Harness"><option value="claude">Claude Code</option><option value="kimi">Kimi Code</option><option value="copilot">GitHub Copilot</option></select>
        <select id="mode" aria-label="Mode"><option value="build">Build</option><option value="ask">Ask</option><option value="review">Review</option></select>
      </div>
    </div>
    <button class="danger" id="stop" hidden>Stop</button>
    <button class="primary" id="send">Send</button>
  </div>
</footer>
<div class="toast" id="toast" hidden></div>
<script>
"use strict";
const $ = (id) => document.getElementById(id);
const el = (tag, cls, text) => { const n = document.createElement(tag); if (cls) n.className = cls; if (text !== undefined) n.textContent = text; return n; };
// Escape first, then the little formatting the answers use.
const rich = (text) => {
  const safe = String(text).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
  return safe.replace(/`([^`\n]+)`/g, "<code>$1</code>").replace(/\*\*([^*\n]+)\*\*/g, "<strong>$1</strong>");
};
const age = (t) => { if (!t) return ""; const s = Math.max(0, Date.now() / 1000 - t);
  return s < 60 ? "now" : s < 3600 ? Math.floor(s / 60) + "m" : s < 86400 ? Math.floor(s / 3600) + "h" : Math.floor(s / 86400) + "d"; };
const stripTeam = (text) => String(text || "").replace(/\n*\s*For the team:[\s\S]*$/, "").trim();

// The pairing arrives in the fragment once; it is kept on this device and removed from the address bar.
const params = new URLSearchParams(location.hash.slice(1));
if (params.get("token")) {
  localStorage.setItem("stellar.token", params.get("token"));
  localStorage.setItem("stellar.name", params.get("name") || "");
}
if (location.hash) history.replaceState(null, "", location.pathname);
const token = localStorage.getItem("stellar.token");
const startView = params.get("view");
// Deep links: #chat=ID opens a chat, #mission=PATH (or a run id) a mission, after the pairing.
let pendingChat = params.get("chat") || "", pendingMission = params.get("mission") || "";
$("server").textContent = localStorage.getItem("stellar.name") || "Stellar";

let socket = null, nextId = 0, pending = new Map(), retry = 1000;
let filePath = "", fileEntries = null, fileText = null, activity = [], query = "";
let view = startView === "files" ? "files" : startView === "missions" || pendingMission ? "missions" : "chats", threads = [], missions = null, thread = null, threadId = "", missionPath = "", streamed = "", running = false;

function banner(text, error) { const b = $("banner"); b.hidden = !text; b.textContent = text || ""; b.className = "banner" + (error ? " error" : ""); }
function toast(text, open) {
  const t = $("toast"); t.textContent = text; t.hidden = false;
  t.onclick = () => { t.hidden = true; if (open) open(); };
  clearTimeout(toast.timer); toast.timer = setTimeout(() => t.hidden = true, 6000);
}
// A notification names a run (an approval) or a mission's path (a schedule); either opens the mission.
function openMission(key) {
  let path = key;
  if (missions) {
    if (missions.active && missions.active.id === key) path = missions.active.workflow_path;
    for (const r of missions.runs || []) if (r.id === key) path = r.workflow_path;
  }
  view = "missions"; thread = null; missionPath = path; render();
}
function call(method, params = {}) {
  return new Promise((resolve, reject) => {
    if (!socket || socket.readyState !== 1) return reject(new Error("Not connected"));
    const id = ++nextId; pending.set(id, { resolve, reject });
    socket.send(JSON.stringify({ jsonrpc: "2.0", id, method, params }));
  });
}

function connect() {
  if (!token) { $("state").textContent = "Not paired"; banner("Open the web link from Stellar's Settings, Remote servers, Pair device, or from stellar-ide serve.", true); return; }
  const scheme = location.protocol === "https:" ? "wss" : "ws";
  socket = new WebSocket(scheme + "://" + location.host + "/rpc?token=" + encodeURIComponent(token));
  socket.onopen = async () => {
    retry = 1000; banner(""); $("state").textContent = "Connected";
    try { const hello = await call("hello"); $("state").textContent = hello.workspace_name; } catch (e) {}
    refreshThreads(); await refreshMissions();
    if (pendingChat) { openThread(pendingChat); pendingChat = ""; }
    else if (pendingMission) { openMission(pendingMission); pendingMission = ""; }
    else if (threadId) openThread(threadId);
    if (view === "files") openPath(fileText ? filePath : filePath, false);
  };
  socket.onmessage = (event) => {
    const message = JSON.parse(event.data);
    if (message.id && pending.has(message.id)) {
      const { resolve, reject } = pending.get(message.id); pending.delete(message.id);
      return message.error ? reject(new Error(message.error.message)) : resolve(message.result);
    }
    notification(message.method, message.params || {});
  };
  socket.onclose = () => {
    for (const { reject } of pending.values()) reject(new Error("Disconnected")); pending.clear();
    $("state").textContent = "Offline";
    banner("Reconnecting… (" + Math.round(retry / 1000) + "s) · is this device on your tailnet?", false);
    setTimeout(connect, retry); retry = Math.min(retry * 2, 30000);
  };
}

function notification(method, p) {
  if (method === "thread.changed") refreshThreads();
  else if (method === "missions.changed") { missions = p; if (view === "missions") render(); }
  else if (method === "mission.notify") toast(p.title + " · " + (p.text || "").split("\n")[0], () => openMission(p.key));
  else if (method === "turn.ended") {
    if (p.thread_id === threadId) { running = false; openThread(threadId); }
    else {
      refreshThreads();
      const t = threads.find((x) => x.id === p.thread_id);
      toast("Chat finished · " + (t ? t.title : "a chat"), () => openThread(p.thread_id));
    }
  }
  else if (method === "turn.event" && p.thread_id === threadId && !p.parent_tool_id) {
    if (p.kind === "delta") { streamed += p.text; renderStream(); }
    else if (p.kind === "message") streamed = "";
    else if (p.kind === "tool" || p.kind === "subagent") {
      // The running turn's Work activity: one row per tool, as on the desktop.
      if (!p.tool_id || !activity.some((a) => a.id === p.tool_id)) {
        activity.push({ id: p.tool_id, name: p.kind === "subagent" ? "Handed to " + p.name : (p.name || "Working"), detail: p.detail || "", status: "running" });
      }
      status((p.name || "Working") + (p.detail ? " · " + p.detail : ""));
      renderActivity();
    } else if (p.kind === "tool_done" || p.kind === "subagent_done") {
      const row = activity.find((a) => a.id === p.tool_id);
      if (row) { row.status = p.is_error ? "failed" : "succeeded"; renderActivity(); }
    }
    else if (p.kind === "thinking") status("Thinking…");
  }
}

async function refreshThreads() { try { threads = await call("threads.list"); if (view === "chats" && !thread) render(); } catch (e) {} }
async function refreshMissions() { try { missions = await call("missions.list"); if (view === "missions") render(); } catch (e) {} }
// A thread opened from a deep link or a toast also opens its chat view.
async function openThread(id) {
  if (id !== threadId) activity = [];
  threadId = id; view = "chats";
  try {
    thread = await call("threads.get", { id }); running = thread.running; streamed = "";
    if (!running) activity = [];
    render(); window.scrollTo(0, document.body.scrollHeight); }
  catch (e) { toast(e.message); }
}
function renderActivity() {
  let box = document.getElementById("activity");
  if (!activity.length || view !== "chats" || !thread) { if (box) box.remove(); return; }
  if (!box) {
    box = el("div", "card"); box.id = "activity";
    const s = document.getElementById("status"); s ? s.before(box) : $("main").append(box);
  }
  box.replaceChildren(el("div", "section", "WORK ACTIVITY"));
  for (const a of activity) {
    const head = el("div", "head");
    head.append(el("span", "dot " + a.status), el("span", "", a.name), el("span", "muted grow", a.detail.slice(0, 120)));
    box.append(head);
  }
}
function status(text) { const s = document.getElementById("status"); if (s) s.textContent = text; }
function renderStream() {
  let node = document.getElementById("stream");
  if (!node) { node = el("div", "msg"); node.id = "stream"; node.append(el("span", "who", "AGENT"), el("div")); $("main").append(node); }
  node.lastChild.innerHTML = rich(streamed); window.scrollTo(0, document.body.scrollHeight);
}

function render() {
  const main = $("main"); main.replaceChildren();
  $("tab-chats").setAttribute("aria-selected", view === "chats"); $("tab-missions").setAttribute("aria-selected", view === "missions");
  $("tab-files").setAttribute("aria-selected", view === "files");
  if (view === "files") { $("composer").hidden = true; return renderFiles(main); }
  $("composer").hidden = !(view === "chats");
  $("stop").hidden = !running; $("send").disabled = running;
  if (view === "chats" && thread) return renderThread(main);
  if (view === "chats") return renderThreads(main);
  if (view === "missions" && missionPath) return renderMission(main);
  renderMissions(main);
}

function renderThreads(main) {
  main.append(el("div", "section", "CHATS"));
  const search = el("input"); search.placeholder = "Search chats…"; search.value = query; search.setAttribute("aria-label", "Search chats");
  search.oninput = () => { query = search.value; renderRows(); };
  const rows = el("div");
  main.append(search, rows);
  // Rows redraw alone, so the search keeps its focus while you type.
  function renderRows() {
    rows.replaceChildren();
    const q = query.trim().toLowerCase();
    const shown = threads.filter((t) => !q || (t.title || "").toLowerCase().includes(q));
    if (!threads.length) rows.append(el("p", "muted", "No chats on this server yet · write one below."));
    else if (!shown.length) rows.append(el("p", "muted", "No chat matches “" + query + "”."));
    for (const t of shown) {
      const row = el("button", "row"); row.append(el("span", "title", t.title), el("span", "detail", t.running ? "running" : t.failed ? "failed" : age(t.updated_at)));
      row.onclick = () => openThread(t.id); rows.append(row);
    }
  }
  renderRows();
}

function renderThread(main) {
  const back = el("button", "flat", "‹ Chats"); back.onclick = () => { thread = null; threadId = ""; render(); };
  const bar = el("div", "actions"); bar.style.justifyContent = "space-between"; bar.style.marginTop = "0";
  bar.append(back);
  if (threadId) {
    const archive = el("button", "flat", "Archive");
    archive.onclick = async () => {
      try { await call("threads.archive", { id: threadId, archived: true }); thread = null; threadId = ""; toast("Archived"); refreshThreads(); render(); }
      catch (e) { toast(e.message); }
    };
    bar.append(archive);
  }
  main.append(bar, el("div", "section", (thread.title || "Chat").toUpperCase()));
  for (const m of thread.messages || []) {
    if (m.close) {
      if (m.close.team_note) main.append(el("p", "muted", "For the team: " + m.close.team_note));
      main.append(el("p", "muted", m.close.summary || ""));
      continue;
    }
    const node = el("div", "msg" + (m.user ? " you" : "") + (m.role === "RUN ERROR" ? " error" : ""));
    if (!m.user) node.append(el("span", "who", m.role === "RUN ERROR" ? "RUN ERROR" : "AGENT"));
    const body = el("div"); body.innerHTML = rich(m.text); node.append(body); main.append(node);
  }
  const s = el("p", "muted", running ? "The agent is working on the server…" : (thread.failed && thread.last_run_error ? "The last run failed · " + thread.last_run_error : ""));
  s.id = "status"; main.append(s);
  if (streamed) renderStream();
  if (running) renderActivity();
}

// Files, read-only: folders first, a file as plain text.
async function openPath(path, isFile) {
  try {
    if (isFile) { fileText = await call("files.read", { path }); }
    else { fileEntries = await call("files.list", { path }); filePath = path; fileText = null; }
    render(); window.scrollTo(0, 0);
  } catch (e) { toast(e.message); }
}
function renderFiles(main) {
  if (fileText) {
    const back = el("button", "flat", "‹ " + (filePath || "Workspace")); back.onclick = () => { fileText = null; render(); };
    main.append(back, el("div", "section", fileText.path.toUpperCase()), el("pre", "file", fileText.text));
    if (fileText.truncated) main.append(el("p", "muted", "Showing the first 256 KB of " + Math.round(fileText.size / 1024) + " KB."));
    return;
  }
  if (!fileEntries) {
    main.append(el("p", "muted", "Loading…"));
    if (socket && socket.readyState === 1) openPath("", false);  // else on connecting
    return;
  }
  if (filePath) {
    const up = el("button", "flat", "‹ " + (filePath.includes("/") ? filePath.slice(0, filePath.lastIndexOf("/")) : "Workspace"));
    up.onclick = () => openPath(filePath.includes("/") ? filePath.slice(0, filePath.lastIndexOf("/")) : "", false); main.append(up);
  }
  main.append(el("div", "section", (filePath || "WORKSPACE").toUpperCase()));
  for (const entry of fileEntries) {
    const row = el("button", "row"); const path = filePath ? filePath + "/" + entry.name : entry.name;
    row.append(el("span", "title", (entry.dir ? "▸ " : "") + entry.name), el("span", "detail", entry.dir ? "" : Math.max(1, Math.round(entry.size / 1024)) + " KB"));
    row.onclick = () => openPath(path, !entry.dir); main.append(row);
  }
}

function renderMissions(main) {
  main.append(el("div", "section", "MISSIONS"));
  if (!missions) { main.append(el("p", "muted", "Loading…")); return; }
  if (!missions.workflows.length) main.append(el("p", "muted", "No missions on this server yet."));
  for (const w of missions.workflows) {
    const row = el("button", "row"); row.append(el("span", "title", w.name), el("span", "detail", w.busy ? "flying" : w.recurrence ? "scheduled" : ""));
    row.onclick = () => { missionPath = w.path; render(); }; main.append(row);
  }
  main.append(el("p", "muted", missions.scheduler.here ? "This server fires the scheduled missions, even while no device is connected."
                                                         : "Scheduled missions are fired by " + (missions.scheduler.holder || "another Stellar") + "."));
}

function renderMission(main) {
  const w = (missions.workflows || []).find((x) => x.path === missionPath); if (!w) { missionPath = ""; return render(); }
  const back = el("button", "flat", "‹ Missions"); back.onclick = () => { missionPath = ""; render(); };
  main.append(back, el("div", "section", w.name.toUpperCase()));
  if (w.description) main.append(el("p", "muted", w.description));
  const run = missions.active && missions.active.workflow_path === w.path ? missions.active : (missions.runs || []).find((r) => r.workflow_path === w.path);
  const flying = run && (run.status === "running" || run.status === "waiting");
  if (run && run.approval) {
    const gate = el("div", "card gate"); gate.append(el("strong", "", "Approval needed"), el("p", "muted", run.approval.prompt));
    const actions = el("div", "actions"), no = el("button", "danger", "Send back"), yes = el("button", "primary", "Approve");
    no.onclick = () => call("mission.approve", { approved: false }).catch((e) => toast(e.message));
    yes.onclick = () => call("mission.approve", { approved: true }).catch((e) => toast(e.message));
    actions.append(no, yes); gate.append(actions); main.append(gate);
  }
  const launch = el("div", "card"), input = el("input"); input.value = w.input_default || ""; input.setAttribute("aria-label", "Mission input");
  const actions = el("div", "actions"), go = el("button", "primary", "Launch"), stop = el("button", "danger", "Stop");
  go.disabled = flying || (missions.active && ["running", "waiting"].includes(missions.active.status)); stop.hidden = !flying;
  go.onclick = () => call("mission.start", { path: w.path, input: input.value }).then(refreshMissions).catch((e) => toast(e.message));
  stop.onclick = () => call("mission.stop").catch((e) => toast(e.message));
  actions.append(stop, go); launch.append(input, actions); main.append(launch);
  main.append(el("div", "section", run ? "FLIGHT · " + (run.scheduled ? "SCHEDULED · " : "") + run.status.toUpperCase() : "FLIGHT · NOT RUN YET"));
  for (const step of (run && run.steps) || []) {
    const card = el("div", "card"), head = el("div", "head");
    head.append(el("span", "dot " + step.status), el("span", "", step.id), el("span", "muted grow", step.type === "approval" ? "human gate" : step.agent), el("span", "muted", step.status));
    card.append(head);
    const text = stripTeam(step.error || step.output);
    if (text) { const body = el("div", "msg"); body.innerHTML = rich(text.length > 400 ? text.slice(0, 400) + "…" : text); card.append(body); }
    main.append(card);
  }
}

$("tab-chats").onclick = () => { view = "chats"; render(); };
$("tab-missions").onclick = () => { view = "missions"; refreshMissions(); render(); };
$("tab-files").onclick = () => { view = "files"; render(); };
$("prompt").oninput = (e) => { e.target.style.height = "auto"; e.target.style.height = Math.min(e.target.scrollHeight, 160) + "px"; };
$("prompt").onkeydown = (e) => { if (e.key === "Enter" && !e.shiftKey && !e.isComposing && matchMedia("(pointer: fine)").matches) { e.preventDefault(); $("send").click(); } };
$("send").onclick = async () => {
  const prompt = $("prompt").value.trim(); if (!prompt) return;
  const params = { prompt, mode: $("mode").value, harness: $("harness").value }; if (threadId) params.thread_id = threadId;
  $("prompt").value = ""; running = true; streamed = ""; activity = [];
  if (!thread) thread = { title: prompt.slice(0, 48), messages: [] };
  thread.messages.push({ role: "YOU", text: prompt, user: true }); render();
  try { const result = await call("turn.start", params); threadId = result.thread_id; } catch (e) { running = false; toast(e.message); render(); }
};
$("stop").onclick = () => threadId && call("turn.stop", { thread_id: threadId }).catch((e) => toast(e.message));
// The harness and mode stay as last chosen on this device.
for (const id of ["harness", "mode"]) {
  const saved = localStorage.getItem("stellar." + id); if (saved) $(id).value = saved;
  $(id).onchange = () => localStorage.setItem("stellar." + id, $(id).value);
}
render(); connect();
</script>
</body>
</html>
)STELLAR";
    return page;
}

} // namespace stellar
