// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of every single day (#2510): only numbers and the neutral names are accepted, and days are added up as the page says.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { isDaysFile, isTodayFile, nextDay } from '../src/lib/day-stats-rules.ts';
import { around, choiceOf, columns, html, midnight, pageDays, viewOfDays, viewOfStats } from '../src/lib/day-stats-view.ts';

const read = (name) => JSON.parse(readFileSync(new URL(`../src/data/${name}`, import.meta.url), 'utf8'));
const stats = read('day-stats.json');
const NONE = { v: 2, last: null, today: null, days: [] }; // no counting of the agents
const put = (file, today = null) => pageDays(file, stats, NONE, today);
const NAMES = ['pc1', 'pc2', 'laptop', 'runner1', 'runner2', 'server'];

/** A made-up day; everything in it depends on the number i. */
const madeUp = (day, i, hours = 24) => ({
	day,
	git: { main: i, written: 2 * i, branches: 10 + i, files: 3, added: 100, removed: 7 },
	issues: { solved: { feature: 1, bug: i, other: 0 }, new: { feature: 0, bug: 2, other: 1 }, dropped: 0, goal: { open: 90 - i, done: 10 + i } },
	builds: {
		jobs: 5, hours: 2, kinds: { branch: 1, joined: 0.5, landing: 0.5, proof: 0, other: 0 }, steps: { windows: 1, linux: 1, test: 0, other: 0 },
		result: { green: 1, red: 0, stopped: 0 }, landed: 1, failed: 0, windows: [10 * i, 10 * i + 1], landing: [],
	},
	own: null,
	machines: NAMES.map((name) => ({ name, cpu: 10 * (i % 10), hours: name === 'pc1' ? null : Array(hours).fill(10 * (i % 10)), memory: 20 + i })),
});
const daysFrom = (first, count) => {
	const days = [];
	for (let day = first, i = 0; i < count; i++, day = nextDay(day)) days.push(madeUp(day, i));
	return { v: 1, days };
};
const text = (h) => h.replace(/<[^>]*>/g, '|');

test('the committed copy is accepted and begins with the project', () => {
	const file = read('day-stats-days.json');
	assert.ok(isDaysFile(file));
	assert.equal(file.days[0].day, '2026-12-13');
	assert.ok(isTodayFile(read('day-stats-today.json')));
});

test('only known fields, numbers and names are accepted, and no hours of pc1', () => {
	const bad = (f) => {
		const file = daysFrom('2026-12-13', 3);
		f(file.days[1], file);
		return !isDaysFile(file);
	};
	assert.ok(!bad(() => {}));
	assert.ok(!bad((d) => ((d.builds = null), (d.git = null))));
	assert.ok(!bad((d) => (d.builds.steps = null)));
	assert.ok(bad((d) => (d.machines[0].hours = Array(24).fill(5))));
	assert.ok(bad((d) => (d.machines[1].name = 'my-computer')));
	assert.ok(bad((d) => (d.machines[1].hours = Array(22).fill(5))));
	assert.ok(bad((d) => (d.git.author = 'x')));
	assert.ok(bad((d) => (d.git.main = '5')));
	assert.ok(bad((d) => (d.git.main = -5)));
	assert.ok(bad((d) => (d.builds.windows = ['x'])));
	assert.ok(bad((d) => delete d.builds.steps));
	assert.ok(bad((d) => (d.note = 1)));
	assert.ok(bad((d) => delete d.own));
	assert.ok(bad((d) => (d.day = '2026-12-20')));
	assert.ok(bad((_, file) => file.days.splice(1, 1)));
	assert.ok(bad((_, file) => (file.days = [])));
	assert.ok(bad((_, file) => (file.at = 1)));
});

test('adding up: counts are sums, use is an average, memory the highest, finished tasks as at the end', () => {
	const p = put(daysFrom('2026-12-13', 10));
	const v = viewOfDays(p, '7d', 'en'); // the days with i = 3 to 9
	assert.equal(v.git.main, 42);
	assert.equal(v.git.added, 700);
	assert.equal(v.git.branches, 16);
	assert.equal(v.issues.solved.bug, 42);
	assert.deepEqual(v.issues.goal, { open: 81, done: 19 });
	assert.equal(v.builds.kinds.joined, 3.5);
	assert.equal(v.rows[5].cpu, 60);
	assert.equal(v.rows[5].memory, 29);
	assert.deepEqual(v.rows[0].cells, [30, 40, 50, 60, 70, 80, 90]);
	assert.equal(v.minutes.windows, 61); // the middle one of all 14 builds, not of the middle values of the days
	assert.equal(v.minutes.wait, null);
	assert.equal(v.bars.length, 7);
	assert.match(v.when, /16.*22 December 2026, 7 whole days/);
});

test('what is missing is a dash and does not lower an average', () => {
	const file = daysFrom('2026-12-13', 3);
	Object.assign(file.days[1], { git: null, issues: null, builds: null });
	file.days[1].machines[5] = { name: 'server', cpu: null, hours: null, memory: null };
	const p = put(file);
	const v = viewOfDays(p, 'all', 'en');
	assert.equal(v.rows[5].cpu, 10);
	assert.deepEqual(v.rows[5].cells, [0, null, 20]);
	assert.match(v.when, /missing for 1 of 3 days/);
	const day = text(html(viewOfDays(p, '2026-12-14', 'en'), 'en'));
	assert.match(day, /Bugs solved\|+–\|+– new found/);
	assert.match(day, /Tasks finished\|+–\|/);
	assert.match(day, /not measured/);
	assert.doesNotMatch(day, /NaN|undefined|null/);
	// the last day without its issues: no share of finished tasks instead of a wrong one
	file.days[2].issues = null;
	assert.match(text(html(viewOfDays(put(file), 'all', 'en'), 'en')), /Tasks finished\|+–\|/);
});

test('every choice makes a whole page in both languages, also the oldest and the newest day', () => {
	const p = put(daysFrom('2026-12-13', 50));
	for (const lang of ['en', 'de'])
		for (const choice of ['7d', '30d', 'all', ...p.days.map((d) => d.day)]) {
			const v = viewOfDays(p, choice, lang);
			assert.doesNotMatch(html(v, lang), /NaN|undefined|null|\[object/, `${choice} ${lang}`);
			assert.equal(v.rows.length, 6);
			for (const r of v.rows) if (r.cells) assert.equal(r.cells.length, v.columns.length, `${choice} ${r.name}`);
			if (p.days.some((d) => d.day === choice)) {
				assert.equal(v.bars.length, 14);
				assert.equal(v.bars.filter((b) => b.on).length, 1);
				assert.equal(v.rows[0].cells, null);
			}
		}
	assert.equal(viewOfDays(p, 'all', 'en').by, 'week');
	assert.equal(viewOfDays(p, '30d', 'en').columns.length, 30);
});

test('the charts of the last 24 hours show the same numbers as the days', () => {
	const p = put(daysFrom('2026-12-13', 20));
	const v = viewOfStats(stats, p, null, 'en');
	assert.equal(v.bars.length, 14);
	assert.deepEqual(v.bars.at(-1), { ...viewOfDays(p, p.days.at(-1).day, 'en').bars.at(-1), on: false });
	assert.doesNotMatch(html(v, 'de'), /NaN|undefined|null/);
});

test('numbers that only some days have say so, a day without builds says that', () => {
	const file = daysFrom('2026-12-13', 7);
	file.days[0].builds.steps = null;
	file.days[6].own = { wait: [3], build: [4] };
	Object.assign(file.days[1].builds, { jobs: 0, hours: 0 });
	const p = put(file);
	const week = text(html(viewOfDays(p, '7d', 'en'), 'en'));
	assert.match(week, /Which step \(5 of 7 days\)/);
	assert.match(week, /wait \/ build \(1 of 7 days\)\|+3 \/ 4 min/);
	assert.match(text(html(viewOfDays(p, '2026-12-14', 'en'), 'en')), /No builds in this time/);
	assert.doesNotMatch(text(html(viewOfDays(p, '2026-12-15', 'en'), 'en')), / of 1 days/);
});

test('weeks begin on Monday and lose no day', () => {
	const p = put(daysFrom('2026-12-13', 50)); // the first day is a Sunday
	const weeks = columns(p.days);
	assert.deepEqual(weeks.map((w) => w.length), [1, 7, 7, 7, 7, 7, 7, 7]);
	assert.equal(weeks[1][0].day, '2026-12-14');
	assert.equal(viewOfDays(p, 'all', 'en').bars.reduce((s, b) => s + b.commits, 0), (49 * 50) / 2);
	assert.equal(columns(p.days.slice(0, 40)).length, 40);
});

test('days with the change of the clock have 23 and 25 hours', () => {
	assert.equal(new Date(midnight('2027-01-05')).toISOString(), '2027-01-04T23:00:00.000Z');
	assert.equal(new Date(midnight('2027-07-05')).toISOString(), '2027-07-04T22:00:00.000Z');
	const labels = (p, day) => viewOfDays(p, day, 'en').columns.map((c) => c.label);
	const spring = put({ v: 1, days: [madeUp('2027-03-28', 1, 23), madeUp('2027-03-29', 2)] });
	assert.deepEqual(labels(spring, '2027-03-28').slice(0, 4), ['0', '1', '3', '4']);
	assert.equal(labels(spring, '2027-03-28').length, 23);
	const autumn = put({ v: 1, days: [madeUp('2027-10-31', 1, 25), madeUp('2027-11-01', 2)] });
	assert.deepEqual(labels(autumn, '2027-10-31').slice(0, 5), ['0', '1', '2', '2', '3']);
	assert.equal(labels(autumn, '2027-11-01').length, 24);
});

test('an address that means nothing falls back to the last 24 hours', () => {
	const choice = (hash, today = true) => choiceOf(hash, '2026-12-13', '2026-12-18', today);
	for (const word of ['2026-12-15', '2026-12-14..2026-12-18', '30d', 'today', 'yesterday']) assert.equal(choice(`#${word}`), word);
	assert.equal(choice('#2026-12-15..2026-12-15'), '2026-12-15');
	assert.equal(choice('#today', false), '24h');
	for (const word of ['', '#', '#24h', '#2026-12-12', '#2026-12-19', '#2026-12-12..2026-12-14', '#2026-12-16..2026-12-14', '#2026-12-14..', '#2026-12-14..2026-12-19', '#8d', '#_top', '#<b>', '#%'])
		assert.equal(choice(word), '24h', word);
});

test('today, yesterday and a time from day to day', () => {
	const open = { v: 1, at: '2026-12-23T12:05:00Z', day: { ...madeUp('2026-12-23', 10), machines: NAMES.map((name) => ({ name, cpu: 50, hours: name === 'pc1' ? null : [...Array(13).fill(50), ...Array(11).fill(null)], memory: 9 })) } };
	assert.ok(isTodayFile(open));
	assert.ok(!isTodayFile({ ...open, note: 1 }));
	assert.ok(!isTodayFile({ ...open, at: 'x' }));
	assert.ok(!isTodayFile({ ...open, day: { ...open.day, name: 'x' } }));
	const p = put(daysFrom('2026-12-13', 10), open);
	const today = viewOfDays(p, 'today', 'en');
	assert.equal(today.git.main, 10);
	assert.match(today.when, /Wednesday, the day so far, up to 13:05/);
	assert.equal(today.rows[1].cells.filter((x) => x === null).length, 11);
	assert.ok(today.bars.at(-1).on);
	assert.equal(viewOfDays(p, 'yesterday', 'en').title, '22 December 2026');
	const some = viewOfDays(p, '2026-12-14..2026-12-16', 'en');
	assert.equal(some.git.main, 1 + 2 + 3);
	assert.match(some.title, /14.*16 December 2026/);
	assert.match(some.when, /3 whole days/);
	assert.equal(some.minutes.windows, 21);
	assert.equal(some.builds.windows, undefined); // the lists of minutes are not added up
	const withToday = viewOfDays(p, '2026-12-22..2026-12-23', 'en');
	assert.equal(withToday.git.main, 9 + 10);
	assert.match(withToday.when, /2 days, the last one up to 13:05/);
	assert.equal(viewOfDays(p, 'all', 'en').git.main, 45); // only whole days
	// a day so far that is over by now is not today any more
	assert.equal(put(daysFrom('2026-12-13', 11), open).today, null);
	assert.throws(() => viewOfDays(put(daysFrom('2026-12-13', 3)), 'today', 'en'));
});

test('the charts show the 14 days around a day', () => {
	const { days } = put(daysFrom('2026-12-13', 40));
	const span = (day) => [around(days, day)[0].day, around(days, day).at(-1).day];
	assert.deepEqual(span('2026-12-13'), ['2026-12-13', '2026-12-26']);
	assert.deepEqual(span('2027-01-21'), ['2027-01-08', '2027-01-21']);
	assert.deepEqual(span('2027-01-01'), ['2026-12-25', '2027-01-07']);
	assert.equal(around(days.slice(0, 3), '2026-12-14').length, 3);
});
