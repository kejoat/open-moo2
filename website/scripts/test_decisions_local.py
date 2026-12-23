# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of decisions_local.py: py -3 -I website/scripts/test_decisions_local.py (own port, temporary folder)."""
import http.client
import importlib.util
import json
import tempfile
import threading
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("decisions_local", HERE / "decisions_local.py")
dl = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dl)

QUESTION = {"id": "Q1", "when": "now", "issue": 7, "title": "A <b>title</b>", "asked": "2026-01-01", "about": "x",
            "options": [{"key": "a", "name": "Yes", "means": "m"}, {"key": "b", "name": "No", "means": "m"}],
            "recommend": "a", "why": "w"}


class LocalPage(unittest.TestCase):
    """One server for each test, with its own questions and answers."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name)
        self.file = root / "decisions.json"
        self.write([QUESTION])
        self.store = dl.Store(self.file, root / "answers")
        self.server = dl.make_server(self.store, 0)
        self.port = self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.tmp.cleanup()

    def write(self, questions):
        """The file with the questions."""
        self.file.write_text(json.dumps({"open": questions, "solved": []}), encoding="utf-8")

    def ask(self, method, path, body=None, **headers):
        """One request; returns the status, the headers and the text."""
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        c.request(method, path, body, {k.replace("_", "-"): v for k, v in headers.items()})
        r = c.getresponse()
        out = r.status, r.headers, r.read().decode("utf-8")
        c.close()
        return out

    def click(self, choice, note="", qid="Q1", secret=None):
        """A click as the page sends it."""
        return self.ask("POST", "/answer", json.dumps({"id": qid, "choice": choice, "note": note}),
                        X_Secret=self.store.secret() if secret is None else secret)

    def test_click_change_take_back(self):
        self.assertEqual(self.click("a")[0], 200)
        self.assertEqual(self.store.states()["Q1"], {"choice": "a", "note": "", "read": False})
        self.click("b", "because")
        self.assertIn("-> b: No", self.store.describe())
        self.assertIn("because", self.store.describe())
        self.click("")
        self.assertEqual(self.store.pending(), [])

    def test_read_and_changed_again(self):
        self.click("a")
        self.store.mark_read(["Q1"])
        self.assertEqual(self.store.pending(), [])
        self.assertTrue(self.store.states()["Q1"]["read"])
        self.click("b")
        self.assertEqual([i for i, _ in self.store.pending()], ["Q1"])

    def test_solved_question_disappears(self):
        self.click("a")
        self.write([])
        self.assertEqual(self.store.pending(), [])
        self.assertEqual(self.click("b")[0], 409)

    def test_foreign_requests_are_refused(self):
        self.assertEqual(self.click("a", secret="wrong")[0], 403)
        self.assertEqual(self.click("a", secret="")[0], 403)
        self.assertEqual(self.ask("GET", "/", Host="example.com")[0], 403)
        self.assertEqual(self.ask("POST", "/answer", "{}", Host="example.com", X_Secret=self.store.secret())[0], 403)
        self.assertEqual(self.ask("OPTIONS", "/answer", Origin="https://example.com")[0], 501)
        self.assertEqual(self.store.load("answers.json"), {})

    def test_bad_input(self):
        self.assertEqual(self.click("z")[0], 409)
        self.assertEqual(self.click("a", qid="Q9")[0], 409)
        self.assertEqual(self.click("a", "x" * (dl.MAX_NOTE + 1))[0], 400)
        for body in ("", "[]", "{", '{"id": 1, "choice": "a", "note": ""}'):
            self.assertEqual(self.ask("POST", "/answer", body, X_Secret=self.store.secret())[0], 400)
        self.assertEqual(self.ask("POST", "/answer", "x" * (dl.MAX_BODY + 1), X_Secret=self.store.secret())[0], 413)
        self.assertEqual(self.ask("GET", "/../secret.txt")[0], 404)

    def test_page(self):
        status, headers, text = self.ask("GET", "/")
        self.assertEqual(status, 200)
        self.assertIn("A &lt;b&gt;title&lt;/b&gt;", text)
        self.assertIn("frame-ancestors 'none'", headers["Content-Security-Policy"])
        self.assertIsNone(headers["Access-Control-Allow-Origin"])
        self.assertTrue(dl.running(self.port))


if __name__ == "__main__":
    unittest.main()
