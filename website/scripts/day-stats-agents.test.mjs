// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI agents on the statistics page (#2511, #2521): only listed makers and well-formed names are accepted, the rows are the total, no counting is a dash.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { isAgentsFile } from '../src/lib/day-stats-rules.ts';
import { html, pageDays, sumAgents, sumWork, topAgents, viewOfDays, viewOfStats } from '../src/lib/day-stats-view.ts';

const read = (name) => JSON.parse(readFileSync(new URL(`../src/data/${name}`, import.meta.url), 'utf8'));
const stats = read('day-stats.json');
const days = read('day-stats-days.json');
const agent = (provider, model, tasks, more = {}) => ({ provider, model, tasks, helpers: 0, hours: tasks / 2, good: 0, checked: 0, ...more });
const some = () => [agent('anthropic', 'claude-x-1', 10, { good: 3, checked: 4, helpers: 6 }), agent('openai', 'gpt-9.1-y', 2), agent('other', 'other', 1)];
const kinds = (n) => ({ coding: 3 * n, design: n, security: 0, routine: 0, other: 0 });
const work = (more = {}) => ({ rows: some(), kinds: kinds(1), minutes: [1, 5, 30], most: 4, ...more });
const text = (h) => h.replace(/<title>[^<]*<\/title>/g, '').replace(/<[^>]*>/g, '|');

test('the committed copy is accepted and has every day of the project', () => {
	const file = read('day-stats-agents.json');
	assert.ok(isAgentsFile(file));
	assert.deepEqual(file.days.map((d) => d.day), days.days.map((d) => d.day));
});

test('only listed makers, well-formed names and numbers pass', () => {
	const bad = (f) => {
		const file = { v: 2, last: work(), today: { day: '2027-01-03', ...work() }, days: [{ day: '2026-12-30', ...work() }, { day: '2027-01-02', ...work({ rows: [], kinds: null, minutes: [], most: 0 }) }] };
		f(file.days[0].rows, file);
		return !isAgentsFile(file);
	};
	assert.ok(!bad(() => {}));
	assert.ok(!bad((_, file) => (file.last = file.today = null)));
	for (const model of ['Claude-X', 'claude x', '<b>', 'a'.repeat(41), '-x', '', 5, 'c:/x', 'other', 'gpt-9.1-y']) assert.ok(bad((r) => (r[0].model = model)), String(model));
	for (const provider of ['acme', 'other', '', null, 'constructor']) assert.ok(bad((r) => (r[0].provider = provider)), String(provider));
	assert.ok(bad((r) => (r[0].tasks = '10')));
	assert.ok(bad((r) => (r[0].tokens = 10)));
	assert.ok(bad((r) => delete r[0].hours));
	assert.ok(bad((r) => (r[0].good = 5)));
	assert.ok(bad((r) => (r[0].helpers = 11)));
	assert.ok(bad((r) => (r[2].model = 'secret-model')));
	assert.ok(bad((_, file) => file.days.reverse()));
	assert.ok(bad((_, file) => (file.project = 1)));
	assert.ok(bad((_, file) => (file.days[0].name = 'x')));
	assert.ok(bad((_, file) => (file.days[0].minutes = ['x'])));
	assert.ok(bad((_, file) => (file.days[0].kinds.games = 1)));
	assert.ok(bad((_, file) => (file.last.day = '2026-12-30')));
	assert.ok(bad((_, file) => delete file.today.day));
	assert.ok(bad((_, file) => (file.today.most = null)));
});

test('days are added up by model, days without a counting are left out', () => {
	assert.equal(sumAgents([null, null]), null);
	const all = sumAgents([some(), null, some()]);
	assert.deepEqual(all.map((r) => [r.model, r.tasks, r.helpers, r.hours, r.good, r.checked]), [['claude-x-1', 20, 12, 10, 6, 8], ['gpt-9.1-y', 4, 0, 2, 0, 0], ['other', 2, 0, 1, 0, 0]]);
	assert.equal(sumWork([null]), null);
	const both = sumWork([work(), null, work({ kinds: null, minutes: [60], most: 9 })]);
	assert.deepEqual([both.kinds, both.minutes, both.most], [kinds(1), [1, 5, 30, 60], 9]);
});

test('seven models have a row, the rest is one row, and the rows are the total', () => {
	const rows = [11, 10, 9, 8, 7, 6, 5, 4, 3].map((n) => agent('google', `gemini-${n}`, n));
	const top = topAgents([agent('other', 'other', 20), ...rows]);
	assert.deepEqual(top.map((r) => [r.model, r.tasks, r.models]), [...[11, 10, 9, 8, 7, 6, 5].map((n) => [`gemini-${n}`, n, 1]), ['other', 27, 3]]);
	assert.equal(top.reduce((s, r) => s + r.tasks, 0), 83);
	assert.equal(topAgents(rows.slice(0, 8)).at(-1).model, 'gemini-4'); // a single rest keeps its name
	assert.equal(topAgents(some()).length, 3);
	assert.equal(topAgents([...rows].reverse())[0].model, 'gemini-11'); // whatever the order in the file
	assert.deepEqual(topAgents([]), []);
});

test('the page: numbers, shares, and a dash where nothing was counted or checked', () => {
	const newest = days.days.at(-1).day;
	const p = pageDays(days, stats, { v: 2, last: null, today: null, days: [{ day: newest, ...work() }] }, null);
	const show = (v) => text(html(v, 'en'));
	const day = show(viewOfDays(p, newest, 'en'));
	assert.match(day, /AI agents: 13 tasks, 3 models/);
	assert.match(day, /claude-x-1\|+10\|+5 h\|+75 %/);
	assert.match(day, /gpt-9\.1-y\|+2\|+1 h\|+–/);
	assert.match(day, /AI work: 7 hours/);
	assert.match(day, /agents \|54 %\|+helpers they started \|46 %/);
	assert.match(day, /Kind of task\|+code \|75 %/);
	assert.match(day, /Typical work for a task\|+5 min/);
	assert.match(show(viewOfDays(p, '7d', 'en')), /AI agents: 13 tasks, 3 models\|1 of 7 days/);
	assert.match(show(viewOfDays(p, '7d', 'en')), /Kind of task \(1 of 7 days\)/);
	assert.match(show(viewOfDays(p, '2026-12-13', 'en')), /AI agents: –, –\|+Not counted in this time/);
	assert.match(show(viewOfStats(stats, p, null, 'en')), /AI agents: –, –\|+Not counted/);
	const nobody = work({ rows: [], kinds: null, minutes: [], most: 0 });
	assert.match(show(viewOfStats(stats, p, nobody, 'en')), /AI agents: 0 tasks, 0 models\|+No agent worked in this time/);
	assert.match(show(viewOfStats(stats, p, work(), 'en')), /AI agents: 13 tasks, 3 models/);
	for (const w of [work(), nobody, null]) assert.doesNotMatch(html(viewOfStats(stats, p, w, 'de'), 'de'), /NaN|undefined|null/);
});

test('the columns of the makers are the tasks of the day', () => {
	const newest = days.days.at(-1).day;
	const p = pageDays(days, stats, { v: 2, last: null, today: null, days: [{ day: newest, ...work() }] }, null);
	const v = viewOfDays(p, '7d', 'en');
	assert.deepEqual(v.bars.at(-1).ai, { anthropic: 10, openai: 2, google: 0, mistral: 0, other: 1 });
	assert.equal(v.bars[0].ai, null);
	assert.match(html(v, 'en'), /10 Anthropic, 2 OpenAI, 1 other/);
	assert.doesNotMatch(html(v, 'en'), /0 Google/); // a maker without a task is not in the key
});

test('every time that can be chosen has the agents', () => {
	const today = read('day-stats-today.json');
	const p = pageDays(days, stats, read('day-stats-agents.json'), today);
	for (const choice of ['yesterday', '7d', '30d', 'all', ...(p.today ? ['today'] : []), ...days.days.map((d) => d.day)]) {
		const page = html(viewOfDays(p, choice, 'en'), 'en');
		assert.doesNotMatch(page, /Not counted|NaN|undefined|null/, choice);
	}
});
