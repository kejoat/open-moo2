// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI agents on the statistics page (#2511): only listed makers and well-formed names are accepted, the rows are the total, no counting is a dash.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { isAgentsFile } from '../src/lib/day-stats-rules.ts';
import { html, pageDays, sumAgents, topAgents, viewOfDays, viewOfStats } from '../src/lib/day-stats-view.ts';

const read = (name) => JSON.parse(readFileSync(new URL(`../src/data/${name}`, import.meta.url), 'utf8'));
const stats = read('day-stats.json');
const days = read('day-stats-days.json');
const agent = (provider, model, tasks, more = {}) => ({ provider, model, tasks, hours: tasks / 2, good: 0, checked: 0, ...more });
const some = () => [agent('anthropic', 'claude-x-1', 10, { good: 3, checked: 4 }), agent('openai', 'gpt-9.1-y', 2), agent('other', 'other', 1)];
const text = (h) => h.replace(/<title>[^<]*<\/title>/g, '').replace(/<[^>]*>/g, '|');

test('the committed copy is accepted', () => assert.ok(isAgentsFile(read('day-stats-agents.json'))));

test('only listed makers, well-formed names and numbers pass', () => {
	const bad = (f) => {
		const file = { v: 1, last: some(), days: [{ day: '2026-12-30', rows: some() }, { day: '2027-01-02', rows: [] }] };
		f(file.days[0].rows, file);
		return !isAgentsFile(file);
	};
	assert.ok(!bad(() => {}));
	assert.ok(!bad((_, file) => (file.last = null)));
	for (const model of ['Claude-X', 'claude x', '<b>', 'a'.repeat(41), '-x', '', 5, 'c:/x', 'other', 'gpt-9.1-y']) assert.ok(bad((r) => (r[0].model = model)), String(model));
	for (const provider of ['acme', 'other', '', null, 'constructor']) assert.ok(bad((r) => (r[0].provider = provider)), String(provider));
	assert.ok(bad((r) => (r[0].tasks = '10')));
	assert.ok(bad((r) => (r[0].tokens = 10)));
	assert.ok(bad((r) => delete r[0].hours));
	assert.ok(bad((r) => (r[0].good = 5)));
	assert.ok(bad((r) => (r[2].model = 'secret-model')));
	assert.ok(bad((_, file) => file.days.reverse()));
	assert.ok(bad((_, file) => (file.project = 1)));
	assert.ok(bad((_, file) => (file.days[0].name = 'x')));
});

test('days are added up by model, days without a counting are left out', () => {
	assert.equal(sumAgents([null, null]), null);
	const all = sumAgents([some(), null, some()]);
	assert.deepEqual(all.map((r) => [r.model, r.tasks, r.hours, r.good, r.checked]), [['claude-x-1', 20, 10, 6, 8], ['gpt-9.1-y', 4, 2, 0, 0], ['other', 2, 1, 0, 0]]);
});

test('five models have a row, the rest is one row, and the rows are the total', () => {
	const rows = [9, 8, 7, 6, 5, 4, 3].map((n) => agent('google', `gemini-${n}`, n));
	const top = topAgents([agent('other', 'other', 20), ...rows]);
	assert.deepEqual(top.map((r) => [r.model, r.tasks, r.models]), [['gemini-9', 9, 1], ['gemini-8', 8, 1], ['gemini-7', 7, 1], ['gemini-6', 6, 1], ['gemini-5', 5, 1], ['other', 27, 3]]);
	assert.equal(top.reduce((s, r) => s + r.tasks, 0), 62);
	assert.equal(topAgents(rows.slice(0, 6)).at(-1).model, 'gemini-4'); // a single rest keeps its name
	assert.equal(topAgents(some()).length, 3);
	assert.equal(topAgents([...rows].reverse())[0].model, 'gemini-9'); // whatever the order in the file
	assert.deepEqual(topAgents([]), []);
});

test('the page: numbers, shares, and a dash where nothing was counted or checked', () => {
	const newest = days.days.at(-1).day;
	const p = pageDays(days, stats, { v: 1, last: null, days: [{ day: newest, rows: some() }] });
	const show = (v) => text(html(v, 'en'));
	const day = show(viewOfDays(p, newest, 'en'));
	assert.match(day, /AI agents: 13 tasks, 3 models\|7:05 to 7:05/);
	assert.match(day, /claude-x-1\|+10\|+5 h\|+75 %/);
	assert.match(day, /gpt-9\.1-y\|+2\|+1 h\|+–/);
	assert.match(show(viewOfDays(p, '7d', 'en')), /AI agents: 13 tasks, 3 models\|1 of 7 days/);
	assert.match(show(viewOfDays(p, '2026-12-13', 'en')), /AI agents: –, –\|+Not counted in this time/);
	assert.match(show(viewOfStats(stats, p, null, 'en')), /AI agents: –, –\|+Not counted/);
	assert.match(show(viewOfStats(stats, p, some(), 'en')), /AI agents: 13 tasks, 3 models\|+claude-x-1|AI agents: 13 tasks, 3 models/);
	assert.doesNotMatch(html(viewOfStats(stats, p, some(), 'de'), 'de'), /NaN|undefined|null/);
});
