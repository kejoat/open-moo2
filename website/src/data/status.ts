// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The state of our issues for the pages: src/data/issues.json (written by scripts/fetch-issues.mjs) and its dates in words.
import file from './issues.json';
import type { Issue, IssueFile } from '../lib/issue-rules';
import type { Lang } from './site';

export const DATA = file as IssueFile;
export const ISSUES = new Map<number, Issue>(DATA.issues.map((i) => [i.n, i]));
const locale = (lang: Lang) => (lang === 'de' ? 'de-AT' : 'en-GB');

/** Day and time of the data in words, in the time of the project (Vienna). */
export const updated = (lang: Lang): string =>
	new Intl.DateTimeFormat(locale(lang), { dateStyle: 'long', timeStyle: 'short', timeZone: 'Europe/Vienna' }).format(new Date(DATA.fetched));

/** A day (YYYY-MM-DD) in words, without the year. */
export const day = (iso: string, lang: Lang): string =>
	new Intl.DateTimeFormat(locale(lang), { day: 'numeric', month: 'long', timeZone: 'UTC' }).format(new Date(iso));
