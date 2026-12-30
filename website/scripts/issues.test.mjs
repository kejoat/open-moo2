// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the self-updating status pages (#635): node --test scripts/issues.test.mjs. No network, made-up issues.
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { faults, milestoneState, planState, rowState, withoutText } from '../src/lib/issue-rules.ts';
import { feminineMods } from './check-i18n.mjs';
import { problems, stale } from './check-plans.mjs';
import { asText, convert, nextPage, readIssues, toList } from './issue-source.mjs';

const NOW = '2026-12-24T12:00Z';
const issue = (n, state = 'open', labels = [], more = {}) => ({ n, state, labels, milestone: '1.0', created: '2026-12-13', closed: state === 'open' ? '' : '2026-12-20', ...more });
const map = (...list) => new Map(list.map((i) => [i.n, i]));
const plan = (...issues) => ({ issues, theme: 'a', en: 'x', de: 'y' });
const raw = (number, more = {}) => ({
	number, state: 'open', state_reason: null, user: { login: 'kejoat' }, labels: [{ name: 'bug' }], milestone: { title: '1.0' },
	created_at: '2026-12-13T10:00:00Z', closed_at: null, title: '<script>', body: 'text', ...more,
});

test('only issues of the owner count, and no title or text is kept', () => {
	assert.equal(convert(raw(1, { user: { login: 'stranger' } })), undefined);
	assert.equal(convert(raw(1, { pull_request: {} })), undefined);
	const i = convert(raw(1, { labels: [{ name: 'ready' }, { name: '::warning::x' }], milestone: { title: '<b>' } }));
	assert.deepEqual(i, { n: 1, state: 'open', labels: ['ready'], milestone: '', created: '2026-12-13', closed: '' });
	assert.throws(() => convert(raw('1')), /not as expected/);
	assert.throws(() => convert({}), /another shape/);
});

test('closed as done, as not planned, as duplicate', () => {
	const closed = (state_reason) => convert(raw(1, { state: 'closed', state_reason, closed_at: '2026-12-20T10:00:00Z' })).state;
	assert.deepEqual(['completed', null, 'not_planned', 'duplicate'].map(closed), ['done', 'done', 'dropped', 'dropped']);
});

test('all pages are read, a failure is tried again, a foreign next page is refused', async () => {
	const second = 'https://api.github.com/x?page=2';
	let calls = 0;
	const get = async (url) => {
		if (++calls === 1) throw new Error('no connection');
		const last = url === second;
		return { ok: true, json: async () => [raw(last ? 1 : 2)], headers: new Headers(last ? {} : { link: `<${second}>; rel="next"` }) };
	};
	assert.deepEqual((await readIssues({ get, wait: 0 })).map((i) => i.n), [1, 2]);
	assert.equal(calls, 3);
	await assert.rejects(readIssues({ get: async () => ({ ok: false, status: 503 }), wait: 0 }), /503 for page 1/);
	assert.throws(() => nextPage('<https://example.com/>; rel="next"'), /outside/);
	assert.throws(() => toList([]), /no issue/);
});

test('the data file is valid JSON', () => {
	const file = { fetched: NOW, live: true, issues: [issue(1), issue(2, 'done')] };
	assert.deepEqual(JSON.parse(asText(file)), file);
});

test('state of a line for players', () => {
	const state = (...list) => planState(plan(...list.map((i) => i.n)), map(...list))?.state;
	assert.equal(state(issue(1, 'open', ['ready'])), 'planned');
	assert.equal(state(issue(1, 'open', ['to-merge'])), 'works');
	assert.equal(state(issue(1, 'open', ['needs-owner'])), 'waiting');
	assert.equal(state(issue(1, 'open', ['needs-owner']), issue(2, 'open', ['in-progress'])), 'works');
	assert.equal(state(issue(1, 'done', ['in-progress'])), 'done');
	assert.equal(state(issue(1, 'open', ['ready']), issue(2, 'done')), 'works');
	assert.equal(state(issue(1, 'open', ['blocked']), issue(2, 'done')), 'planned');
	assert.equal(state(issue(1, 'dropped')), 'dropped');
	assert.equal(state(issue(1, 'dropped'), issue(2, 'done')), 'done');
	assert.equal(planState(plan(9), map()), undefined);
	const both = planState(plan(1, 2), map(issue(1, 'done'), issue(2, 'done', [], { closed: '2026-12-22' })));
	assert.deepEqual(both, { state: 'done', done: 2, total: 2, closed: '2026-12-22', later: '' });
	assert.equal(planState(plan(1), map(issue(1, 'open', [], { milestone: 'X.X' }))).later, 'after');
	assert.equal(planState(plan(1), map(issue(1, 'open', ['deferred', 'ready']))).later, 'putoff');
});

test('state of a row of the comparison page', () => {
	const row = { state: 'open', issue: 5, done: 'menu' };
	assert.equal(rowState({ state: 'part' }, map(issue(5))), 'part');
	assert.equal(rowState(row, map()), 'open');
	assert.equal(rowState(row, map(issue(5, 'open', ['in-progress']))), 'works');
	assert.equal(rowState(row, map(issue(5))), 'planned');
	assert.equal(rowState(row, map(issue(5, 'done'))), 'menu');
	assert.equal(rowState(row, map(issue(5, 'dropped'))), 'dropped');
	// confirmed in the original: the row says so until the repair is there (#887)
	const real = { ...row, state: 'confirmed' };
	assert.equal(rowState(real, map()), 'confirmed');
	assert.equal(rowState(real, map(issue(5))), 'confirmed-planned');
	assert.equal(rowState(real, map(issue(5, 'open', ['to-merge']))), 'confirmed-works');
	assert.equal(rowState(real, map(issue(5, 'open', ['needs-owner']))), 'waiting');
	assert.equal(rowState(real, map(issue(5, 'done'))), 'menu');
	// only a hypothesis: closed as not planned, but not refuted
	assert.equal(rowState({ ...row, done: 'open' }, map(issue(5, 'dropped'))), 'open');
});

test('a milestone is done with the last issue of its rest', () => {
	assert.equal(milestoneState('mostly', [1, 2], map(issue(1, 'done'), issue(2))), 'mostly');
	assert.equal(milestoneState('mostly', [1, 2], map(issue(1, 'done'), issue(2, 'done'))), 'done');
	assert.equal(milestoneState('mostly', [1], map()), 'mostly');
	assert.equal(milestoneState('partly', undefined, map()), 'partly');
});

test('faults are counted without those of our tools', () => {
	const old = { closed: '2026-12-01' };
	const list = [issue(1, 'done', ['bug']), issue(2, 'done', ['bug'], old), issue(3, 'open', ['bug']), issue(4, 'done', ['bug', 'area:ci']), issue(5, 'dropped', ['bug'])];
	assert.deepEqual(faults(list, NOW), { lately: 1, all: 2, open: 1 });
});

test('wishes without a text are named', () => {
	const wish = (n, state, labels = []) => issue(n, state, ['enhancement', ...labels]);
	const list = [wish(1, 'open'), wish(2, 'open'), wish(3, 'open'), wish(4, 'open', ['area:ci']), issue(5, 'open', ['bug']), wish(6, 'done'), wish(11, 'done')];
	assert.deepEqual(withoutText(list, [plan(2)], [3], 10, NOW), [1, 11]);
});

test('faults of the tables are found', () => {
	const table = (plans, left_out = []) => ({ themes: [{ id: 'a' }], plans, left_out });
	const none = { groups: [], ideas: [] };
	assert.deepEqual(problems(table([plan(1)]), none), []);
	const bad = problems(table([plan(1), { ...plan(1), theme: 'b', de: ' ' }, plan()], [1]), none).join('\n');
	for (const part of [/theme 'b'/, /text 'de'/, /two lines/, /left_out/, /list of numbers/]) assert.match(bad, part);
	const rows = { groups: [{ rows: [{ n: 1, state: 'open', issue: 7 }] }], ideas: [{ n: 2, state: 'menu' }] };
	assert.match(problems(table([]), rows).join('\n'), /row 1: has issue #7[^]*idea 2: the state 'menu'/);
});

test('finished work that still stands as open is named (#2522)', () => {
	const table = (row, idea) => ({ reviewed: '2026-12-01', groups: [{ rows: [{ n: 1, state: 'part', ...row }] }], ideas: [{ n: 2, state: 'open', ...idea }] });
	const fixes = [{ id: 'fix.x', state: 'switch', evidence: { ref: 'P1' } }];
	const list = [issue(5, 'done'), issue(6), issue(7, 'dropped')];
	const of = (row, idea, line = '', day = '2026-12-20') => stale(table(row, idea), fixes, line, list, day);
	const menu = { state: 'menu' };
	assert.match(of({}, {}).join(), /^comparison\.json, row 1 says 'part'.*fix\.x$/);
	for (const row of [{ issue: 9 }, menu, { n: 3 }]) assert.deepEqual(of(row, {}), []);
	assert.match(of(menu, {}, '', '2027-01-20').join(), /ideas 2: not looked at/);
	for (const idea of [{ checked: '2027-01-10' }, { issue: 9 }, { state: 'have' }]) assert.deepEqual(of(menu, idea, '', '2027-01-20'), []);
	assert.deepEqual(of(menu, {}, 'x\r\n| M1 | done (#5); open: a (#5, #6), b (#7) |'), ['docs/roadmap/README.md, line 2: closed, but named as open: #5, #7']);
	assert.deepEqual(of(menu, {}, '| M1 | done (#5); open: a (#6) |'), []);
});

test('German texts say "der Mod" (#2522)', () => {
	assert.deepEqual(feminineMods('Der Titel einer Mod\r\nund Eine Mod.'), ['1: einer Mod', '2: Eine Mod']);
	assert.deepEqual(feminineMods('ein Mod, der Mod, dieser Mod, jeder Mod, einen Mod, die Mods, eine Mod-Liste'), []);
});

test('every text of the comparison page needs a German one', () => {
	const of = (row, idea, title = { title: 'x', de: 'y' }) => problems({ themes: [], plans: [], left_out: [] }, { groups: [{ ...title, rows: [row] }], ideas: [idea] });
	const row = { n: 1, state: 'open', see: 'a', when: 'b', want: 'c', de: { see: 'd', when: 'e', want: 'f' } };
	const idea = { n: 2, state: 'have', what: 'a', gain: 'b', de: { what: 'c', gain: 'd' } };
	assert.deepEqual(of(row, idea), []);
	assert.deepEqual(of({ ...row, note: 'g', de: { ...row.de, note: 'h' } }, idea), []);
	const bad = (...a) => of(...a).join('\n');
	assert.match(bad({ ...row, de: undefined }, idea), /'de.see'[^]*'de.when'[^]*'de.want' is missing/);
	assert.match(bad({ ...row, note: 'g' }, idea), /row 1: the German text 'de.note' is missing/);
	assert.match(bad({ ...row, de: { ...row.de, note: 'h' } }, idea), /'de.note' has no English text/);
	assert.match(bad(row, { ...idea, reason: 'x' }), /idea 2: the German text 'de.reason' is missing/);
	assert.match(bad(row, { ...idea, de: { what: 'a', gain: ' ' } }), /'de.what' is the English one[^]*'de.gain' is missing/);
	assert.match(bad(row, { ...idea, de: { ...idea.de, titel: 'x' } }), /'de.titel' is not a text/);
	assert.match(bad(row, idea, { title: 'x' }), /group 'x'/);
	assert.match(bad({ ...row, state: 'confirmed' }, idea), /'confirmed' needs the issue/);
	assert.match(bad({ ...row, state: 'confirmed', issue: 7, done: 'confirmed' }, idea), /'done' must name/);
	assert.match(bad({ ...row, state: 'dropped' }, idea), /'dropped' needs a 'reason'/);
});
