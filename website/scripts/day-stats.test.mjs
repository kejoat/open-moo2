// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of the last 24 hours (#2505): the committed copy is right, and nothing but numbers and the neutral names is accepted.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { isDayStats } from '../src/lib/day-stats-rules.ts';

const copy = () => JSON.parse(readFileSync(new URL('../src/data/day-stats.json', import.meta.url), 'utf8'));
const changed = (f) => {
	const d = copy();
	f(d);
	return isDayStats(d);
};

test('the committed copy is accepted', () => assert.ok(isDayStats(copy())));
test('a part without an answer may be empty', () => {
	assert.ok(changed((d) => (d.builds = null)));
	assert.ok(changed((d) => (d.machines[0].hours[3] = null)));
});
test('other machine names, texts and unknown fields are refused', () => {
	assert.ok(!changed((d) => (d.machines[0].name = 'my-computer')));
	assert.ok(!changed((d) => (d.machines[0].address = 1)));
	assert.ok(!changed((d) => (d.git.main = 'many')));
	assert.ok(!changed((d) => (d.git.author = 5)));
	assert.ok(!changed((d) => (d.note = 'x')));
	assert.ok(!changed((d) => d.machines.pop()));
	assert.ok(!changed((d) => (d.at = 'today')));
	assert.ok(!changed((d) => (d.issues.trend_new = [1])));
});
