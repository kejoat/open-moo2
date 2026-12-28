// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Rules of the counting of visits (#1897), without a browser so that they can be tested (scripts/counting.test.mjs):
// the two identifiers, what a browser signal means, and which stored answer holds for which services.

/** The two identifiers of src/data/counting.json; an empty one switches its service off. */
export interface Counting {
	goatcounter: string;
	google: string;
}
/** unasked = the box is shown; signal = the browser asks not to be tracked, so nothing is asked or counted. */
export type State = 'signal' | 'unasked' | 'yes' | 'no';

/** Key of the answer in localStorage. */
export const ANSWER_KEY = 'openmoo2-counting';
/** GoatCounter's script on our own site: fixed version v5 and the check number its makers publish for it. */
export const GOATCOUNTER_FILE = '/vendor/goatcounter-count.v5.js';
export const GOATCOUNTER_HASH = 'sha384-atnOLvQb9t+jTSipvd75X2yginT4PjVbqDdlJAmxMm+wYElFmeR6EmLP5bYeoRVQ';

/** Reads the configuration; a wrong identifier stops the build instead of counting into nowhere. */
export function readCounting(raw: { goatcounter_code?: unknown; google_measurement_id?: unknown }): Counting {
	const text = (name: string, value: unknown, form: RegExp, example: string): string => {
		if (typeof value !== 'string' || (value !== '' && !form.test(value))) {
			throw new Error(`counting.json: ${name} is ${JSON.stringify(value)}, expected "" or a text like "${example}"`);
		}
		return value;
	};
	return {
		goatcounter: text('goatcounter_code', raw.goatcounter_code, /^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$/, 'my-code'),
		google: text('google_measurement_id', raw.google_measurement_id, /^G-[A-Z0-9]{4,20}$/, 'G-XXXXXXXXXX'),
	};
}

/** Names of the services that are switched on, as they are stored with a yes. */
export function services(c: Counting): string[] {
	return [c.goatcounter && 'goatcounter', c.google && 'google'].filter(Boolean);
}

/** Do Not Track (also its older spellings) or Global Privacy Control. */
export function browserSaysNo(nav: { doNotTrack?: unknown; globalPrivacyControl?: unknown }, win: { doNotTrack?: unknown } = {}): boolean {
	return [nav.doNotTrack, win.doNotTrack].some((v) => v === '1' || v === 'yes') || nav.globalPrivacyControl === true;
}

/** The text to store: "no", or "yes" with the services the visitor was asked about. */
export function answerText(yes: boolean, c: Counting): string {
	return yes ? `yes ${services(c).join(' ')}` : 'no';
}

/** What holds now. A yes counts only for the services it named: with a further one the question comes again. */
export function stateOf(stored: string | null, signal: boolean, c: Counting): State {
	if (signal) return 'signal';
	if (stored === 'no') return 'no';
	const [word, ...named] = (stored ?? '').split(' ');
	return word === 'yes' && services(c).every((s) => named.includes(s)) ? 'yes' : 'unasked';
}
