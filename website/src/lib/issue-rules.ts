// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How the state of our own issues becomes a state on the pages (#635). Pure functions without data, so that
// scripts/issues.test.mjs and scripts/check-plans.mjs can use them without Astro.

/** One issue as scripts/fetch-issues.mjs writes it. No title and no text: the pages show only words of our own. */
export interface Issue {
	n: number;
	state: 'open' | 'done' | 'dropped';
	labels: string[];
	milestone: string;
	created: string;
	closed: string;
}
export interface IssueFile {
	fetched: string;
	live: boolean;
	issues: Issue[];
}
/** One line for players (src/data/plans.json): the issues behind it, its theme and its text in both languages. */
export interface Plan {
	issues: number[];
	theme: string;
	en: string;
	de: string;
}
export type PlanState = 'works' | 'planned' | 'waiting' | 'done' | 'dropped';
export interface PlanView {
	state: PlanState;
	/** Parts that are finished, and all parts. */
	done: number;
	total: number;
	/** Day on which the last part was finished; only for the state done. */
	closed: string;
	/** Every open part comes after version 1.0, or is put off; else empty. */
	later: '' | 'after' | 'putoff';
}

export const LATELY_DAYS = 14;
const has = (i: Issue, ...labels: string[]) => labels.some((l) => i.labels.includes(l));

/** Whether the day lies in the last LATELY_DAYS days before the moment the data were read. */
export function lately(day: string, fetched: string): boolean {
	return day !== '' && Date.parse(fetched) - Date.parse(day) <= LATELY_DAYS * 86_400_000;
}

/** State of an open issue by its labels. */
export function openState(i: Issue): 'works' | 'planned' | 'waiting' {
	if (has(i, 'in-progress', 'to-merge')) return 'works';
	return has(i, 'needs-owner') ? 'waiting' : 'planned';
}

/**
 * State of a line with one or several issues; undefined when the data know none of them (an old copy).
 * Work on one part counts for the line. A line with finished parts and a next one that can start is in the works too.
 */
export function planState(plan: Plan, issues: Map<number, Issue>): PlanView | undefined {
	const known = plan.issues.flatMap((n) => issues.get(n) ?? []);
	if (!known.length) return undefined;
	const parts = known.filter((i) => i.state !== 'dropped');
	const open = parts.filter((i) => i.state === 'open');
	const done = parts.length - open.length;
	const view = { done, total: parts.length, closed: '', later: '' as PlanView['later'] };
	if (!parts.length) return { ...view, state: 'dropped' };
	if (!open.length) return { ...view, state: 'done', closed: parts.map((i) => i.closed).sort().at(-1) ?? '' };
	const states = open.map(openState);
	if (states.includes('works')) return { ...view, state: 'works' };
	if (states.includes('waiting')) return { ...view, state: 'waiting' };
	if (done && open.some((i) => has(i, 'ready') && !has(i, 'deferred'))) return { ...view, state: 'works' };
	const later = open.every((i) => has(i, 'deferred')) ? 'putoff' : open.every((i) => i.milestone === 'X.X' || has(i, 'deferred')) ? 'after' : '';
	return { ...view, state: 'planned', later };
}

/** Faults repaired: in the last days and in all; and how many known ones are open. Faults of our tools do not count. */
export function faults(issues: Issue[], fetched: string): { lately: number; all: number; open: number } {
	const bugs = issues.filter((i) => has(i, 'bug') && !has(i, 'area:tools', 'area:ci', 'area:docs'));
	const done = bugs.filter((i) => i.state === 'done');
	return { lately: done.filter((i) => lately(i.closed, fetched)).length, all: done.length, open: bugs.filter((i) => i.state === 'open').length };
}

/**
 * State of a row of the comparison page. Without an issue, or when the data do not know it, the written state stays.
 * `done` is the state the row gets when its issue is closed as done; "dropped" stands for closed as not planned. Two exceptions (#887):
 * a fault confirmed in the original says so while its repair is still to come, and a row with `done` "open" stays open when its issue
 * is closed as not planned: nothing to repair as long as nobody has met the fault in a game.
 */
export function rowState(row: { state: string; issue?: number; done?: string }, issues: Map<number, Issue>): string {
	const i = row.issue === undefined ? undefined : issues.get(row.issue);
	if (!i) return row.state;
	if (i.state === 'open') {
		const s = openState(i);
		return row.state === 'confirmed' && s !== 'waiting' ? `confirmed-${s}` : s;
	}
	if (i.state === 'dropped') return row.done === 'open' ? 'open' : 'dropped';
	return row.done ?? row.state;
}

/** Milestone: its written state until the last of the issues named as its rest is finished. */
export function milestoneState<S extends string>(state: S, rest: number[] | undefined, issues: Map<number, Issue>): S | 'done' {
	return rest?.length && rest.every((n) => (issues.get(n)?.state ?? 'open') !== 'open') ? 'done' : state;
}

/** Wishes for players that have no line in the table yet. `reviewed`: finished ones up to this number were gone through. */
export function withoutText(issues: Issue[], plans: Plan[], leftOut: number[], reviewed: number, fetched: string): number[] {
	const known = new Set([...plans.flatMap((p) => p.issues), ...leftOut]);
	return issues
		.filter((i) => has(i, 'enhancement') && !has(i, 'area:re', 'area:tools', 'area:ci', 'area:docs', 'documentation') && !known.has(i.n))
		.filter((i) => i.state === 'open' || (i.state === 'done' && i.n > reviewed && lately(i.closed, fetched)))
		.map((i) => i.n);
}
