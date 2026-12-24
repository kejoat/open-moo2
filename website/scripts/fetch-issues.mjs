// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// npm run issues: writes src/data/issues.json new from GitHub. `--from FILE` takes the answer out of a file instead (a
// list of pages, as `gh api --paginate --slurp` writes it); pages.yml does that, so no script of ours gets its token.
// When GitHub cannot be reached, the committed copy stays with its date and is marked as a copy ("live": false), which
// the pages say. Exit code: 0 = new data, 3 = the copy is used, anything else = a fault of this script or the copy.
import { readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { asText, readIssues, toList } from './issue-source.mjs';

const FILE = fileURLToPath(new URL('../src/data/issues.json', import.meta.url));
const at = process.argv.indexOf('--from');
try {
	const issues = at < 0 ? await readIssues() : toList(JSON.parse(readFileSync(process.argv[at + 1], 'utf8')).flat());
	writeFileSync(FILE, asText({ fetched: new Date().toISOString().slice(0, 16) + 'Z', live: true, issues }));
	console.log(`issues: ${issues.length} read from GitHub`);
} catch (e) {
	const copy = JSON.parse(readFileSync(FILE, 'utf8'));
	writeFileSync(FILE, asText({ ...copy, live: false }));
	const why = String(e?.message ?? e).replace(/\s+/g, ' ').slice(0, 200);
	console.log(`issues: GitHub could not be read (${why}); the copy of ${copy.fetched} is used`);
	process.exitCode = 3;
}
