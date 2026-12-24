// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Checks the hand-written tables behind the status pages (#635): src/data/plans.json and src/data/comparison.json (states,
// issues, and that every text for players is there in German too, #713). Faults of the tables end with exit code 1. Wishes for players that have no text yet are
// only named: a new issue must not stop the website. --live asks GitHub instead of the file and writes nothing;
// --ci marks the names as warnings of a server run.
import { readFileSync } from 'node:fs';
import { withoutText } from '../src/lib/issue-rules.ts';
import { readIssues } from './issue-source.mjs';

const read = (name) => JSON.parse(readFileSync(new URL(`../src/data/${name}`, import.meta.url), 'utf8'));
const FAULT = ['menu', 'part', 'known', 'safe', 'confirmed', 'dropped', 'open'];
const IDEA = ['have', 'partly', 'asked', 'open'];
const number = (n) => Number.isInteger(n) && n > 0;
const rowsOf = (comparison) => [...comparison.groups.flatMap((g) => g.rows), ...comparison.ideas];

// texts of the comparison page that need a German one in `de`; 'note' and 'reason' only where there is an English one
const TEXTS = { row: ['see', 'when', 'want', 'note', 'reason'], idea: ['what', 'gain', 'reason'] };

/** Texts of a row or an idea that are missing, still English, or left over in German. */
function untranslated(name, r, fields) {
	const out = [];
	for (const f of fields) {
		const en = r[f]?.trim();
		const de = r.de?.[f]?.trim();
		if (!en && !['note', 'reason'].includes(f)) out.push(`${name}: the text '${f}' is missing`);
		else if (en && !de) out.push(`${name}: the German text 'de.${f}' is missing`);
		else if (en && en === de) out.push(`${name}: the German text 'de.${f}' is the English one`);
		else if (!en && de) out.push(`${name}: 'de.${f}' has no English text '${f}'`);
	}
	for (const f of Object.keys(r.de ?? {})) if (!fields.includes(f)) out.push(`${name}: 'de.${f}' is not a text of the page`);
	return out;
}

/** Every fault of the two tables, as sentences. */
export function problems(plans, comparison) {
	const out = [];
	const seen = new Set();
	for (const p of plans.plans) {
		const name = `plans.json, line ${JSON.stringify(p.issues)}`;
		const list = Array.isArray(p.issues) ? p.issues : [];
		if (!list.length || !list.every(number)) out.push(`${name}: 'issues' must be a list of numbers`);
		if (!plans.themes.some((t) => t.id === p.theme)) out.push(`${name}: the theme '${p.theme}' does not exist`);
		for (const l of ['en', 'de']) if (!p[l]?.trim()) out.push(`${name}: the text '${l}' is missing`);
		for (const n of list) {
			if (seen.has(n)) out.push(`plans.json: #${n} stands in two lines`);
			seen.add(n);
		}
	}
	for (const n of plans.left_out) if (seen.has(n)) out.push(`plans.json: #${n} has a text and stands in 'left_out' too`);
	for (const g of comparison.groups) if (!g.title?.trim() || !g.de?.trim() || g.title === g.de) out.push(`comparison.json, group '${g.title}': needs a title and a German one in 'de'`);
	for (const r of rowsOf(comparison)) {
		const states = comparison.ideas.includes(r) ? IDEA : FAULT;
		const name = `comparison.json, ${states === IDEA ? 'idea' : 'row'} ${r.n}`;
		if (!states.includes(r.state)) out.push(`${name}: the state '${r.state}' does not exist`);
		out.push(...untranslated(name, r, states === IDEA ? TEXTS.idea : TEXTS.row));
		// a confirmed fault waits for its repair, so it names the issue; what is no fault says why (#887)
		if (r.state === 'confirmed' && r.issue === undefined) out.push(`${name}: 'confirmed' needs the issue of its repair; a fault that stays is 'known'`);
		if (r.state === 'dropped' && !r.reason?.trim()) out.push(`${name}: 'dropped' needs a 'reason'`);
		if (r.issue === undefined) continue;
		if (!number(r.issue)) out.push(`${name}: 'issue' must be a number`);
		if (!states.includes(r.done) || r.done === 'confirmed') out.push(`${name}: has issue #${r.issue}, so 'done' must name its state after the work (${states.filter((s) => s !== 'confirmed').join(', ')})`);
	}
	return out;
}

if (import.meta.main) {
	const plans = read('plans.json');
	const comparison = read('comparison.json');
	const live = process.argv.includes('--live');
	const mark = process.argv.includes('--ci') ? '::warning::' : '';
	const file = live ? { fetched: new Date().toISOString(), issues: await readIssues() } : read('issues.json');
	const bad = problems(plans, comparison);
	for (const b of bad) console.error(b);
	for (const n of withoutText(file.issues, plans.plans, plans.left_out, plans.reviewed, file.fetched))
		console.log(`${mark}plans: #${n} has no text for players yet (website/src/data/plans.json, or its 'left_out')`);
	const dropped = new Set(file.issues.filter((i) => i.state === 'dropped').map((i) => i.n));
	for (const r of rowsOf(comparison))
		if (dropped.has(r.issue) && !r.reason && r.done !== 'open') console.log(`${mark}comparison: #${r.issue} was closed as not planned; number ${r.n} needs a short 'reason' and 'de.reason'`);
	if (bad.length) process.exit(1);
	const texts = comparison.groups.length + rowsOf(comparison).reduce((n, r) => n + Object.keys(r.de).length, 0);
	console.log(`plans ok: ${plans.plans.length} lines for players, ${texts} texts of the comparison page in German too, state of the issues ${file.fetched}`);
}
