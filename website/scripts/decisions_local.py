# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The owner's page for answering the open questions by a click (issue #431). Runs only on this computer.

  pyw -3 -I website/scripts/decisions_local.py --open     serve the page and open it in the default browser
  py  -3 -I website/scripts/decisions_local.py --wait     wait for answers that were not read yet, print them, end
  py  -3 -I website/scripts/decisions_local.py --pending  print them at once, without waiting
  py  -3 -I website/scripts/decisions_local.py --read Q1 Q3   mark their answers as read

Questions: website/src/data/decisions.json, read again for every view. Answers: local/decisions/ (git-ignored).
Safety: bound to 127.0.0.1; a request needs the right Host, a click also the page's own secret, so no other computer
and no foreign website can answer. The server ends by itself half an hour after the last page was closed.
"""
import argparse
import hmac
import json
import os
import re
import secrets
import socket
import sys
import threading
import time
import webbrowser
from datetime import datetime
from html import escape
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

PORT = 4280
IDLE_SECONDS = 30 * 60
QUIET_SECONDS = 45  # --wait: so long without a further click, then the answers are handed over together
MAX_NOTE = 2000
MAX_BODY = 16 * 1024
NAME = "openmoo2-decisions"

REPO = Path(__file__).resolve().parents[2]
ISSUES = "https://github.com/kejoat/open-moo2/issues/"
VIEWER = REPO / "website" / "src" / "scripts"  # picture-view.js and .css, the same as on the public page
PICTURES = REPO / "docs" / "screenshots" / "decisions"
CREDIT = "Screenshot: Master of Orion II: Battle at Antares (c) 1996 Simtex / MicroProse"


class Store:
    """Questions and answers on the disk. answers.json is written only by the page, read.json only by the session."""

    def __init__(self, questions: Path, folder: Path):
        self.questions = questions
        self.folder = folder
        self.lock = threading.Lock()

    def data(self) -> dict:
        """The questions as they are in the file now."""
        return json.loads(self.questions.read_text(encoding="utf-8"))

    def pictures(self) -> set[str]:
        """File names of the pictures that open questions show; nothing else is ever served."""
        return {i["file"] for q in self.data()["open"] for g in q.get("pictures", []) for i in g["images"]}

    def load(self, name: str) -> dict:
        """One of our own files, empty when it does not exist yet."""
        try:
            return json.loads((self.folder / name).read_text(encoding="utf-8"))
        except FileNotFoundError:
            return {}

    def save(self, name: str, value: dict) -> None:
        """Writes to a second file first, so a reader never sees half a file."""
        self.folder.mkdir(parents=True, exist_ok=True)
        part = self.folder / f"{name}.{os.getpid()}.part"
        part.write_text(json.dumps(value, indent=1, ensure_ascii=False), encoding="utf-8")
        for attempt in range(20):  # Windows refuses to replace a file that somebody reads at this moment
            try:
                os.replace(part, self.folder / name)
                return
            except PermissionError:
                if attempt == 19:
                    raise
                time.sleep(0.05)

    def secret(self) -> str:
        """The page's secret; kept, so an open page still works after the server was started again."""
        path = self.folder / "secret.txt"
        if not path.exists():
            self.folder.mkdir(parents=True, exist_ok=True)
            path.write_text(secrets.token_urlsafe(32), encoding="ascii")
        return path.read_text(encoding="ascii").strip()

    def own(self) -> dict:
        """Pictures of this computer only, own/pictures.json beside the answers: {"Q1": [{title, note, images}]}. They are never
        part of the project, so the public page cannot show them."""
        try:
            return json.loads((self.folder / "own" / "pictures.json").read_text(encoding="utf-8"))
        except OSError:
            return {}

    def answer(self, qid: str, choice: str, note: str) -> str | None:
        """Keeps an answer; returns what is wrong with it, or None. No choice and no note takes the answer back."""
        question = next((q for q in self.data()["open"] if q["id"] == qid), None)
        if question is None:
            return "This question is not open any more."
        if choice and choice not in [o["key"] for o in question["options"]]:
            return "This choice does not exist."
        with self.lock:
            answers = self.load("answers.json")
            if choice or note:
                answers[qid] = {"choice": choice, "note": note, "time": datetime.now().isoformat()}
            else:
                answers.pop(qid, None)
            self.save("answers.json", answers)
        return None

    def states(self) -> dict:
        """Per answered open question: choice, note and whether the session has read it."""
        read = self.load("read.json")
        still_open = {q["id"] for q in self.data()["open"]}
        return {qid: {"choice": a["choice"], "note": a["note"], "read": read.get(qid) == a["time"]}
                for qid, a in self.load("answers.json").items() if qid in still_open}

    def pending(self) -> list[tuple[str, dict]]:
        """Answers to open questions that were not read yet, in the order of the questions."""
        states, answers = self.states(), self.load("answers.json")
        return [(q["id"], answers[q["id"]]) for q in self.data()["open"]
                if q["id"] in states and q["id"] in answers and not states[q["id"]]["read"]]

    def mark_read(self, ids: list[str]) -> None:
        """Notes which version of an answer was read; a later change counts as new."""
        answers, read = self.load("answers.json"), self.load("read.json")
        read.update({i: answers[i]["time"] for i in ids if i in answers})
        self.save("read.json", read)

    def describe(self) -> str:
        """The unread answers as text for the session."""
        titles = {q["id"]: q for q in self.data()["open"]}
        lines = []
        for qid, a in self.pending():
            q = titles[qid]
            name = next((o["name"] for o in q["options"] if o["key"] == a["choice"]), "no choice, only a note")
            lines.append(f"{qid} (#{q['issue']}) {q['title']}\n  -> {a['choice'] or '-'}: {name}  [{a['time'][:16]}]")
            if a["note"]:
                lines.append("  note: " + a["note"].replace("\n", "\n        "))
        return "\n".join(lines)


STYLE = """
:root{color-scheme:dark;--bg:#0a1020;--s1:#101a2e;--s2:#16223b;--l1:#24334f;--l2:#3a4d70;--t:#e8eef8;--m:#a3b3cc;
--a1:#5ad1f5;--a2:#ffc145;--ok:#5ee0a0;--bad:#ff8f8f}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--t);font:17px/1.6 'IBM Plex Sans','Segoe UI',
system-ui,sans-serif}main{max-width:min(1500px,96vw);margin:0 auto;padding:2.5rem 0 5rem}h1{font-size:2.4rem;margin:0 0 .5rem}
h2,summary{font-size:1.5rem;font-weight:600;margin:2.5rem 0 1rem}h3{font-size:1.2rem;line-height:1.35;margin:.25rem 0 .5rem}
p{margin:0 0 .6rem}a{color:var(--a1);text-decoration:none}a:hover{text-decoration:underline}.n{font-size:1rem;
font-weight:400;color:var(--m)}.q{background:var(--s1);border:1px solid var(--l1);border-radius:10px;
padding:1.25rem 1.4rem;margin-bottom:1.25rem}.meta{display:flex;flex-wrap:wrap;gap:.25rem .9rem;font-size:.9rem;
color:var(--m)}.meta strong{color:var(--a2)}.state{margin-left:auto;color:var(--ok)}.state.bad{color:var(--bad)}
.o{display:flex;gap:.9rem;width:100%;text-align:left;font:inherit;color:inherit;background:none;cursor:pointer;
border:1px solid transparent;border-radius:8px;padding:.8rem .9rem;margin-top:.35rem;transition:background .12s,
border-color .12s}.o:hover,.o:focus-visible{background:#1d2f52;border-color:var(--a1);outline:none}
.o:hover .k,.o:focus-visible .k{border-color:var(--a1);color:var(--a1)}.o.on{background:#12372f;border-color:var(--ok)}
.o.on .k{background:var(--ok);border-color:var(--ok);color:#06101f}.k{flex:none;width:1.8rem;height:1.8rem;
line-height:1.7rem;text-align:center;border:1px solid var(--l2);border-radius:50%;font-weight:600}.o span{display:block}.o>span:last-child{flex:1}
.o>span:last-child{flex:1}.o .tag{display:inline;margin-left:.6rem;font-size:.85rem;color:var(--ok)}.why{color:var(--m)}.note{display:flex;gap:.6rem;
margin-top:.9rem;align-items:flex-end}textarea{flex:1;min-height:2.7rem;font:inherit;color:inherit;background:var(--bg);
border:1px solid var(--l1);border-radius:8px;padding:.5rem .7rem;resize:vertical}textarea:focus{outline:none;
border-color:var(--a1)}.send{font:inherit;color:var(--t);background:var(--s2);border:1px solid var(--l2);
border-radius:8px;padding:.5rem 1rem;cursor:pointer}.send:hover{border-color:var(--a1);color:var(--a1)}
.pics h4 .tag{margin-left:.6rem;font-size:.85rem;color:var(--ok)}.points{margin:1.2rem 0;padding:0;list-style:none;counter-reset:p}.points>li{counter-increment:p;border-top:1px solid var(--l2);
padding:.9rem 0}.points>li>strong{font-size:1.05rem}.points>li>strong::before{content:'(' counter(p) ') '}.points dl{margin:.5rem 0 0}
.points dl>div{display:grid;grid-template-columns:11rem 1fr;gap:.2rem 1rem;margin:.35rem 0}.points dt{color:var(--m)}.points dd{margin:0}
@media(max-width:40rem){.points dl>div{grid-template-columns:1fr}}
.s{border-top:1px solid var(--l1);padding:1rem 0 .6rem}.done{color:var(--ok)}.eff{color:var(--m)}summary{cursor:pointer}
h4{font-size:1.05rem;margin:0 0 .2rem}.pics{margin:1.2rem 0}.pics>div{display:flex;flex-wrap:wrap;gap:.75rem}figure{margin:0;
min-width:0;flex:1 1 240px}figure.w640{flex:640 1 160px}figure.w960{flex:960 1 240px}figure.w1280{flex:1280 1 320px}figure.w1920{flex:1920 1 480px}figure.w2560{flex:2560 1 640px}
img{display:block;width:100%;height:auto;border:1px solid var(--l2);border-radius:4px}figcaption,.credit{font-size:.85rem;
color:var(--m)}
"""

SCRIPT = """
const secret = document.body.dataset.secret;
// Colours the chosen answer and says whether it was read.
function show(q, s) {
  q.querySelectorAll('.o').forEach(b => {
    const on = !!s && b.dataset.key === s.choice;
    b.classList.toggle('on', on); b.setAttribute('aria-pressed', on);
  });
  const e = q.querySelector('.state');
  e.classList.remove('bad');
  const what = !s ? '' : [s.choice && `choice ${s.choice}`, s.note && 'your note'].filter(Boolean).join(' and ');
  e.textContent = !what ? '' : `\\u2713 saved: ${what}${s.read ? ' (read, decision follows)' : ''}`;
  q.dataset.note = s ? s.note : '';
  q.querySelector('.back').hidden = !s || !s.choice;
}
// A note that was typed but not saved yet; nothing may throw it away.
const unsaved = q => q.querySelector('textarea').value.trim() !== (q.dataset.note ?? '');
function fail(q, text) { const e = q.querySelector('.state'); e.classList.add('bad'); e.textContent = text; }
async function send(q, choice) {
  const note = q.querySelector('textarea').value.trim();
  try {
    const r = await fetch('/answer', {method: 'POST', headers: {'Content-Type': 'application/json', 'X-Secret': secret},
      body: JSON.stringify({id: q.id, choice, note})});
    const s = await r.json();
    if (r.ok) { show(q, s.state); } else { fail(q, s.error); }
  } catch { fail(q, 'Not saved: open the page again with the desktop shortcut.'); }
}
const chosen = q => q.querySelector('.o.on')?.dataset.key ?? '';
document.querySelectorAll('.q').forEach(q => {
  // Every click saves the choice together with the note; only the button below takes a choice back.
  q.querySelectorAll('.o').forEach(b => b.addEventListener('click', () => send(q, b.dataset.key)));
  q.querySelector('.back').addEventListener('click', () => send(q, ''));
  q.querySelector('.send:not(.back)').addEventListener('click', () => send(q, chosen(q)));
});
// Shows when the session has read an answer, and loads the page again when the questions changed.
async function refresh(first) {
  try {
    const s = await (await fetch('/state')).json();
    if (s.version !== document.body.dataset.version) {
      const typing = [...document.querySelectorAll('.q')].some(unsaved);
      if (!typing && !document.querySelector('dialog[open]')) location.reload();
      return;
    }
    document.querySelectorAll('.q').forEach(q => {
      if (first && s.states[q.id]) q.querySelector('textarea').value = s.states[q.id].note;
      show(q, s.states[q.id]);
    });
  } catch { /* the server is closed; a click says what to do */ }
}
refresh(true); setInterval(refresh, 5000);
"""


def version_of(store: Store) -> str:
    """Changes whenever the file with the questions changes."""
    return str(store.questions.stat().st_mtime_ns)


def render(store: Store, secret: str, nonce: str) -> str:
    """The whole page. Every text from the data is escaped."""
    data = store.data()

    def option(q: dict, o: dict) -> str:
        best = o["key"] == q["recommend"]
        tag = '<span class="tag">Recommended</span>' if best else ""
        why = f'<span class="why">{escape(q["why"])}</span>' if best else ""
        return (f'<button type="button" class="o" data-key="{escape(o["key"])}" aria-pressed="false">'
                f'<span class="k">{escape(o["key"])}</span><span><strong>{escape(o["name"])}</strong>{tag}'
                f'<span>{escape(o["means"])}</span>{why}</span></button>')

    def pictures(q: dict) -> str:
        """The comparisons of a question, side by side."""
        out = ""
        groups = [(g, "own") for g in store.own().get(q["id"], [])] + [(g, "pictures") for g in q.get("pictures", [])]
        for g, where in groups:
            only = '<span class="tag">only on this PC</span>' if where == "own" else ""
            out += f'<section class="pics"><h4>{escape(g["title"])}{only}</h4><p>{escape(g.get("note", ""))}</p><div>'
            for i in g["images"]:
                url = f'/{where}/{escape(i["file"])}'
                out += (f'<figure class="w{int(i["width"])}"><a href="{url}" '
                        f'data-view="{escape(q["id"] + ", " + g["title"] + ": " + i["label"])}"><img src="{url}" '
                        f'alt="{escape(i["alt"])}" width="{int(i["width"])}" height="{int(i["height"])}" loading="lazy">'
                        f'</a><figcaption>{escape(i["label"])}</figcaption></figure>')
            out += "</div></section>"
        return out + (f'<p class="credit">A click on a picture fills the window with it: another click zooms in, the arrow '
                      f'keys change the picture, Escape closes. {CREDIT}</p>' if out else "")

    def points(q: dict) -> str:
        """Several things in one question, numbered, each with its rows."""
        rows = lambda p: "".join(f'<div><dt>{escape(r["label"])}</dt><dd>{escape(r["text"])}</dd></div>' for r in p["rows"])
        items = "".join(f'<li><strong>{escape(p["title"])}</strong><dl>{rows(p)}</dl></li>' for p in q.get("points", []))
        return f'<ol class="points">{items}</ol>' if items else ""

    def question(q: dict) -> str:
        return (f'<article class="q" id="{escape(q["id"])}"><p class="meta"><strong>{escape(q["id"])}</strong>'
                f'<a href="{ISSUES}{int(q["issue"])}" target="_blank" rel="noreferrer">#{int(q["issue"])}</a>'
                f'<span>asked {escape(q["asked"])}</span><span class="state" role="status"></span></p>'
                f'<h3>{escape(q["title"])}</h3><p>{escape(q["about"])}</p>'
                + points(q) + pictures(q)
                + "".join(option(q, o) for o in q["options"])
                + f'<div class="note"><textarea rows="3" maxlength="{MAX_NOTE}" aria-label="Note" '
                  'placeholder="Note or another answer (optional)"></textarea>'
                  '<button type="button" class="send">Save note</button>'
                  '<button type="button" class="send back" hidden>Take choice back</button></div></article>')

    def solved(s: dict) -> str:
        link = f'<a href="{ISSUES}{int(s["issue"])}" target="_blank" rel="noreferrer">#{int(s["issue"])}</a>' \
            if s.get("issue") else ""
        return (f'<article class="s"><p class="meta"><span class="done">✓ solved</span><strong>{escape(s["id"])}</strong>'
                f'{link}<span>{escape(s["date"])}</span></p><h3>{escape(s["title"])}</h3><p>{escape(s["decision"])}</p>'
                f'<p class="eff"><strong>For the game:</strong> {escape(s["effect"])}</p></article>')

    parts = []
    for when, label in (("now", "Needed now"), ("later", "Can wait")):
        items = [q for q in data["open"] if q["when"] == when]
        if items:
            parts.append(f'<h2>{label} <span class="n">{len(items)}</span></h2>' + "".join(map(question, items)))
    if not data["open"]:
        parts.append("<p>No question is open at the moment.</p>")
    is_open = "" if data["open"] else " open"
    viewer_style, viewer = ((VIEWER / f"picture-view.{kind}").read_text(encoding="utf-8") for kind in ("css", "js"))
    return (f'<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" '
            f'content="width=device-width,initial-scale=1"><title>OpenMOO2 decisions</title>'
            f'<style nonce="{nonce}">{STYLE}{viewer_style}</style></head><body data-secret="{escape(secret)}" '
            f'data-version="{version_of(store)}"><main><h1>Decisions</h1><p>Click a choice to answer. It is saved at '
            f'once; another click changes it. The choice and your note are always saved together. This page runs only on '
            f'your computer.</p><p>All questions are about the <strong>Remake</strong>, the default mode. '
            f'<strong>Classic</strong> stays the original game, with nothing but its optional bug fixes.</p>{"".join(parts)}<details{is_open}><summary>Solved <span class="n">'
            f'{len(data["solved"])}</span></summary>{"".join(map(solved, data["solved"]))}</details></main>'
            f'<script nonce="{nonce}">{SCRIPT}</script><script nonce="{nonce}">{viewer}</script></body></html>')


def make_server(store: Store, port: int) -> ThreadingHTTPServer:
    """The local server; `last_request` tells how long nobody has used it."""
    secret = store.secret()

    class Handler(BaseHTTPRequestHandler):
        """GET / and /state, POST /answer; everything else is refused."""

        server_version = NAME
        sys_version = ""

        def log_message(self, *args) -> None:
            """No log: under pyw there is no place for it."""

        def reply(self, code: int, body: str | bytes, kind: str = "application/json", nonce: str = "") -> None:
            """Sends the answer; nothing is cached, loaded from elsewhere or shown inside another page."""
            raw = body if isinstance(body, bytes) else body.encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", kind if isinstance(body, bytes) else f"{kind}; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Cross-Origin-Resource-Policy", "same-origin")
            self.send_header("Content-Security-Policy",
                             f"default-src 'none'; style-src 'nonce-{nonce}'; script-src 'nonce-{nonce}'; "
                             "img-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'")
            self.end_headers()
            self.wfile.write(raw)

        def host_ok(self) -> bool:
            """Refuses a foreign name that points to this computer (DNS rebinding)."""
            real = self.server.server_address[1]
            if self.headers.get("Host") in (f"127.0.0.1:{real}", f"localhost:{real}"):
                self.server.last_request = time.monotonic()
                return True
            self.reply(403, '{"error": "Only for this computer."}')
            return False

        def do_GET(self) -> None:  # noqa: N802 (name given by the base class)
            """The page, or the state of the answers."""
            if not self.host_ok():
                return
            if self.path == "/":
                nonce = secrets.token_urlsafe(16)
                self.reply(200, render(store, secret, nonce), "text/html", nonce)
            elif self.path == "/state":
                self.reply(200, json.dumps({"name": NAME, "version": version_of(store), "states": store.states()}))
            elif self.path.startswith("/pictures/") and self.path[10:] in store.pictures():
                try:
                    self.reply(200, (PICTURES / self.path[10:]).read_bytes(), "image/webp")
                except OSError:
                    self.reply(404, '{"error": "The picture is missing."}')
            elif self.path.startswith("/own/") and self.path[5:] in {i["file"] for gs in store.own().values() for g in gs for i in g["images"]} \
                    and re.fullmatch(r"[a-z0-9-]+\.webp", self.path[5:]):
                try:
                    self.reply(200, (store.folder / "own" / self.path[5:]).read_bytes(), "image/webp")
                except OSError:
                    self.reply(404, '{"error": "The picture is missing."}')
            else:
                self.reply(404, '{"error": "Not found."}')

        def do_POST(self) -> None:  # noqa: N802
            """One answer; only from our own page, which knows the secret."""
            if not self.host_ok():
                return
            size = self.headers.get("Content-Length", "")
            if not re.fullmatch(r"\d{1,6}", size) or int(size) > MAX_BODY:
                self.close_connection = True
                self.reply(413, '{"error": "Too long."}')
                return
            raw = self.rfile.read(int(size))
            if self.path != "/answer" or not hmac.compare_digest(
                    self.headers.get("X-Secret", "").encode("utf-8", "replace"), secret.encode("ascii")):
                self.reply(403, '{"error": "Not allowed."}')
                return
            try:
                body = json.loads(raw)
                qid, choice, note = body["id"], body["choice"], body["note"]
                if not all(isinstance(v, str) for v in (qid, choice, note)) or len(note) > MAX_NOTE:
                    raise ValueError
            except (ValueError, KeyError, TypeError):
                self.reply(400, '{"error": "Not understood."}')
                return
            wrong = store.answer(qid, choice, note.strip())
            if wrong:
                self.reply(409, json.dumps({"error": wrong}))
            else:
                self.reply(200, json.dumps({"state": store.states().get(qid)}))

    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    server.daemon_threads = True
    server.last_request = time.monotonic()
    return server


def running(port: int) -> bool:
    """Whether our own server already answers on this port."""
    try:
        with socket.create_connection(("127.0.0.1", port), timeout=1) as s:
            s.sendall(f"GET /state HTTP/1.0\r\nHost: 127.0.0.1:{port}\r\n\r\n".encode("ascii"))
            return NAME.encode("ascii") in s.recv(4096)
    except OSError:
        return False


def serve(store: Store, port: int, open_page: bool) -> int:
    """Serves until nobody has used the page for a while; a second start only opens the page."""
    url = f"http://127.0.0.1:{port}/"
    if not running(port):
        server = make_server(store, port)
        threading.Thread(target=server.serve_forever, daemon=True).start()
    else:
        server = None
    if open_page:
        webbrowser.open(url)
    while server and time.monotonic() - server.last_request < IDLE_SECONDS:
        time.sleep(5)
    return 0


def wait(store: Store) -> int:
    """Ends as soon as there are unread answers and the owner has not clicked for a moment."""
    while True:
        pending = store.pending()
        if pending:
            newest = max(datetime.fromisoformat(a["time"]) for _, a in pending)
            if (datetime.now() - newest).total_seconds() >= QUIET_SECONDS:
                print(store.describe())
                return 0
        time.sleep(3)


def main() -> int:
    """Command line; see the text at the top."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--open", action="store_true", help="open the page in the default browser")
    parser.add_argument("--wait", action="store_true", help="wait for unread answers and print them")
    parser.add_argument("--pending", action="store_true", help="print the unread answers now")
    parser.add_argument("--read", nargs="+", metavar="ID", help="mark answers as read")
    parser.add_argument("--port", type=int, default=PORT)
    parser.add_argument("--questions", type=Path, default=REPO / "website" / "src" / "data" / "decisions.json")
    parser.add_argument("--folder", type=Path, default=REPO / "local" / "decisions")
    a = parser.parse_args()
    if sys.stdout is not None:
        sys.stdout.reconfigure(encoding="utf-8")
    store = Store(a.questions, a.folder)
    if a.read:
        store.mark_read(a.read)
        return 0
    if a.pending:
        print(store.describe() or "no unread answers")
        return 0
    return wait(store) if a.wait else serve(store, a.port, a.open)


if __name__ == "__main__":
    sys.exit(main())
