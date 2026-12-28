// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the rules for counting visits (#1897): node --test scripts/counting.test.mjs. No network, made-up identifiers.
// What the pages do in a real browser is tested by scripts/counting-browser.mjs.
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { answerText, browserSaysNo, GOATCOUNTER_FILE, GOATCOUNTER_HASH, readCounting, services, stateOf } from '../src/lib/counting.ts';

const BOTH = { goatcounter: 'made-up', google: 'G-MADEUP0000' };
const read = (path) => readFileSync(new URL(path, import.meta.url));

test('the committed configuration is valid', () => {
	readCounting(JSON.parse(read('../src/data/counting.json')));
});

test('empty identifiers switch the services off, wrong ones stop the build', () => {
	const raw = (goatcounter_code, google_measurement_id) => ({ goatcounter_code, google_measurement_id });
	assert.deepEqual(services(readCounting(raw('', ''))), []);
	assert.deepEqual(services(readCounting(raw('made-up', ''))), ['goatcounter']);
	assert.deepEqual(services(readCounting(raw('', 'G-MADEUP0000'))), ['google']);
	for (const bad of ['https://made-up.goatcounter.com', 'Made-Up', 'a b', '-a', undefined]) assert.throws(() => readCounting(raw(bad, '')), /goatcounter_code/);
	for (const bad of ['UA-1234-1', 'g-madeup0000', 'G-', 'G-MADEUP0000"', null]) assert.throws(() => readCounting(raw('', bad)), /google_measurement_id/);
});

test('the signals of a browser', () => {
	assert.equal(browserSaysNo({ doNotTrack: '1' }), true);
	assert.equal(browserSaysNo({ doNotTrack: 'yes' }), true);
	assert.equal(browserSaysNo({}, { doNotTrack: '1' }), true);
	assert.equal(browserSaysNo({ globalPrivacyControl: true }), true);
	assert.equal(browserSaysNo({ doNotTrack: null, globalPrivacyControl: false }), false);
	assert.equal(browserSaysNo({ doNotTrack: '0' }), false);
	assert.equal(browserSaysNo({ doNotTrack: 'unspecified' }), false);
});

test('an answer holds for the services it named; a signal goes before every answer', () => {
	const yes = answerText(true, BOTH);
	assert.equal(stateOf(yes, false, BOTH), 'yes');
	assert.equal(stateOf(yes, true, BOTH), 'signal');
	assert.equal(stateOf(yes, false, { ...BOTH, google: '' }), 'yes');
	assert.equal(stateOf(answerText(true, { ...BOTH, google: '' }), false, BOTH), 'unasked');
	assert.equal(stateOf(answerText(false, BOTH), false, BOTH), 'no');
	for (const other of [null, '', 'true', 'yes', 'yesgoatcounter google']) assert.equal(stateOf(other, false, BOTH), 'unasked');
});

test("GoatCounter's script is the unchanged version its makers publish the check number of", () => {
	const hash = createHash('sha384').update(read(`../public${GOATCOUNTER_FILE}`)).digest('base64');
	assert.equal(`sha384-${hash}`, GOATCOUNTER_HASH);
});
