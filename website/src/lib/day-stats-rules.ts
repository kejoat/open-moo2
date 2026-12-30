// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the files with numbers may hold, the last 24 hours (#2505) and every single day (#2510): numbers, times and the neutral machine names,
// nothing else. A third file has the AI agents (#2511, #2521): numbers, days, makers of a fixed list and well-formed names of models;
// a fourth one the day that is not over yet (#2521).
// A part whose source did not answer is null and shown as a dash.
type Num = number | null;
type Kinds = { feature: number; bug: number; other: number };
export interface Machine { name: string; cpu: Num; hours: Num[]; memory: Num; memory_all: Num }
export interface DayStats {
	v: number;
	at: string;
	git: { main: number; written: number; branches: number; files: number; added: number; removed: number; trend: number[] } | null;
	issues: { solved: Kinds; new: Kinds; dropped: number; goal: { open: number; done: number }; trend_solved: number[]; trend_new: number[] } | null;
	builds: {
		jobs: number; hours: number;
		kinds: { branch: number; joined: number; landing: number; proof: number; other: number };
		steps: { windows: number; linux: number; test: number; other: number };
		windows_minutes: Num; result: { green: number; red: number; stopped: number }; landed: number; failed: number; landing_minutes: Num;
	} | null;
	own: { wait_minutes: Num; build_minutes: Num } | null;
	machines: Machine[];
}

/** One finished day, 00:00 to 24:00 in Vienna. The lists of minutes hold every single build, so that typical minutes of many days can be found. */
export interface Day {
	day: string;
	git: { main: number; written: number; branches: number; files: number; added: number; removed: number } | null;
	issues: { solved: Kinds; new: Kinds; dropped: number; goal: { open: number; done: number } } | null;
	builds: {
		jobs: number; hours: number;
		kinds: { branch: number; joined: number; landing: number; proof: number; other: number };
		/** null: on the first days one step did the compiling and the tests */
		steps: { windows: number; linux: number; test: number; other: number } | null;
		result: { green: number; red: number; stopped: number }; landed: number; failed: number; windows: number[]; landing: number[];
	} | null;
	own: { wait: number[]; build: number[] } | null;
	/** hours: 23, 24 or 25 values; null = only the average is published (always for pc1) or nothing was measured */
	machines: { name: string; cpu: Num; hours: Num[] | null; memory: Num }[];
}
/** The work of one AI model; helpers = the tasks that another agent started; good of checked = accepted at the first check. */
export interface Agent { provider: string; model: string; tasks: number; helpers: number; hours: number; good: number; checked: number }
/** The AI agents in a time. kinds: only known since 2026-12-26; minutes: the work of every single task; most: agents at work at the same time. */
export interface Work { rows: Agent[]; kinds: { coding: number; design: number; security: number; routine: number; other: number } | null; minutes: number[]; most: number }
export interface AgentsFile { v: number; last: Work | null; today: (Work & { day: string }) | null; days: (Work & { day: string })[] }
/** The day that is not over yet, as it was at the time "at". */
export interface TodayFile { v: number; at: string; day: Day }
export interface DaysFile { v: number; days: Day[] }

const MACHINES = ['pc1', 'pc2', 'laptop', 'runner1', 'runner2', 'server'];
/** Shape of a part: 'n' a number, '?' a number or null, 14 or 24 a list of that length, 'list' a list of numbers,
 *  'day' the hours of one day or null, an object its fields. */
type Shape = 'n' | '?' | 14 | 24 | 'list' | 'day' | { [field: string]: Shape };
const KINDS: Shape = { feature: 'n', bug: 'n', other: 'n' };
const PARTS: { [part: string]: Shape } = {
	git: { main: 'n', written: 'n', branches: 'n', files: 'n', added: 'n', removed: 'n', trend: 14 },
	issues: { solved: KINDS, new: KINDS, dropped: 'n', goal: { open: 'n', done: 'n' }, trend_solved: 14, trend_new: 14 },
	builds: {
		jobs: 'n', hours: 'n', kinds: { branch: 'n', joined: 'n', landing: 'n', proof: 'n', other: 'n' }, steps: { windows: 'n', linux: 'n', test: 'n', other: 'n' },
		windows_minutes: '?', result: { green: 'n', red: 'n', stopped: 'n' }, landed: 'n', failed: 'n', landing_minutes: '?',
	},
	own: { wait_minutes: '?', build_minutes: '?' },
};
const MACHINE: Shape = { cpu: '?', hours: 24, memory: '?', memory_all: '?' };

const isNumber = (v: unknown): boolean => typeof v === 'number' && Number.isFinite(v) && v >= 0;
function fits(v: unknown, shape: Shape): boolean {
	if (shape === 'n') return isNumber(v);
	if (shape === '?') return v === null || isNumber(v);
	if (typeof shape === 'number') return Array.isArray(v) && v.length === shape && v.every((x) => isNumber(x) || (shape === 24 && x === null));
	if (shape === 'list') return Array.isArray(v) && v.every(isNumber);
	if (shape === 'day') return v === null || (Array.isArray(v) && v.length >= 23 && v.length <= 25 && v.every((x) => x === null || isNumber(x)));
	if (typeof v !== 'object' || v === null || Array.isArray(v)) return false;
	const o = v as Record<string, unknown>;
	return Object.keys(o).length === Object.keys(shape).length && Object.entries(shape).every(([k, s]) => k in o && fits(o[k], s));
}

/** True when the data hold exactly the known fields, every one with a number (or null where that is allowed). */
export function isDayStats(v: unknown): v is DayStats {
	if (typeof v !== 'object' || v === null) return false;
	const d = v as Record<string, unknown>;
	if (d.v !== 1 || typeof d.at !== 'string' || !/^\d{4}-\d\d-\d\dT\d\d:00:00Z$/.test(d.at)) return false;
	if (Object.keys(d).length !== Object.keys(PARTS).length + 3) return false;
	if (!Object.entries(PARTS).every(([k, s]) => k in d && (d[k] === null || fits(d[k], s)))) return false;
	return areMachines(d.machines, MACHINE);
}

/** True for the six machines in their order, each with exactly the fields of the shape. */
function areMachines(v: unknown, shape: Shape): boolean {
	if (!Array.isArray(v) || v.length !== MACHINES.length) return false;
	return v.every((m: unknown, i: number) => {
		if (typeof m !== 'object' || m === null) return false;
		const { name, ...rest } = m as Record<string, unknown>;
		return name === MACHINES[i] && fits(rest, shape);
	});
}

const { trend: _commits, ...GIT_DAY } = PARTS.git as { [field: string]: Shape };
const { trend_solved: _solved, trend_new: _new, ...ISSUES_DAY } = PARTS.issues as { [field: string]: Shape };
const { windows_minutes: _windows, landing_minutes: _landing, steps: STEPS, ...BUILDS } = PARTS.builds as { [field: string]: Shape };
const DAY_PARTS: { [part: string]: Shape } = { git: GIT_DAY, issues: ISSUES_DAY, builds: { ...BUILDS, windows: 'list', landing: 'list' }, own: { wait: 'list', build: 'list' } };
const DAY_MACHINE: Shape = { cpu: '?', hours: 'day', memory: '?' };

const isDate = (v: unknown): v is string => typeof v === 'string' && /^\d{4}-\d\d-\d\d$/.test(v) && !Number.isNaN(Date.parse(v));
/** The day after a day like 2026-12-24. */
export const nextDay = (day: string): string => new Date(Date.parse(`${day}T00:00:00Z`) + 86_400_000).toISOString().slice(0, 10);

/** True for one day with exactly the known fields, only numbers, and no hours of pc1. */
function isDay(x: unknown): x is Day {
	if (typeof x !== 'object' || x === null) return false;
	const d = x as Record<string, unknown>;
	if (!isDate(d.day) || Object.keys(d).length !== Object.keys(DAY_PARTS).length + 2) return false;
	const parts = Object.entries(DAY_PARTS).every(([k, s]) => {
		if (!(k in d)) return false;
		if (d[k] === null) return true;
		if (k !== 'builds') return fits(d[k], s);
		const { steps, ...rest } = d[k] as Record<string, unknown>;
		return steps !== undefined && (steps === null || fits(steps, STEPS!)) && fits(rest, s);
	});
	return parts && areMachines(d.machines, DAY_MACHINE) && (d.machines as Day['machines'])[0]!.hours === null;
}

/** True when the file holds the days without a gap. */
export function isDaysFile(v: unknown): v is DaysFile {
	if (typeof v !== 'object' || v === null) return false;
	const f = v as Record<string, unknown>;
	if (f.v !== 1 || Object.keys(f).length !== 2 || !Array.isArray(f.days) || f.days.length === 0) return false;
	let expected: unknown = (f.days[0] as Record<string, unknown> | null)?.day;
	return f.days.every((d: unknown) => {
		if (!isDay(d) || d.day !== expected) return false;
		expected = nextDay(d.day);
		return true;
	});
}

export function isTodayFile(v: unknown): v is TodayFile {
	if (typeof v !== 'object' || v === null) return false;
	const f = v as Record<string, unknown>;
	return f.v === 1 && Object.keys(f).length === 3 && typeof f.at === 'string' && /^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$/.test(f.at) && isDay(f.day);
}

const MAKERS = ['anthropic', 'openai', 'google', 'mistral'];
const AGENT: Shape = { tasks: 'n', helpers: 'n', hours: 'n', good: 'n', checked: 'n' };
const WORK_KINDS: Shape = { coding: 'n', design: 'n', security: 'n', routine: 'n', other: 'n' };

/** True for a list of models: a maker of the list and a narrow name, or "other" for both; no model twice. */
function areAgents(v: unknown): v is Agent[] {
	if (!Array.isArray(v)) return false;
	const names = new Set<unknown>();
	return v.every((r: unknown) => {
		if (typeof r !== 'object' || r === null) return false;
		const { provider, model, ...rest } = r as Record<string, unknown>;
		if (names.has(model)) return false;
		names.add(model);
		const known = MAKERS.includes(provider as string) && typeof model === 'string' && /^[a-z0-9][a-z0-9.-]{0,39}$/.test(model) && model !== 'other';
		return (known || (provider === 'other' && model === 'other')) && fits(rest, AGENT) && (rest.good as number) <= (rest.checked as number) && (rest.helpers as number) <= (rest.tasks as number);
	});
}

/** True for the numbers of a time, with the day it is about when dated. */
function isWork(v: unknown, dated: boolean): boolean {
	if (typeof v !== 'object' || v === null) return false;
	const w = v as Record<string, unknown>;
	if (Object.keys(w).length !== (dated ? 5 : 4) || (dated && !isDate(w.day))) return false;
	return areAgents(w.rows) && (w.kinds === null || fits(w.kinds, WORK_KINDS)) && fits(w.minutes, 'list') && isNumber(w.most);
}

/** True when the file of the agents holds only the known fields and names, its days in order. */
export function isAgentsFile(v: unknown): v is AgentsFile {
	if (typeof v !== 'object' || v === null) return false;
	const f = v as Record<string, unknown>;
	if (f.v !== 2 || Object.keys(f).length !== 4 || !(f.last === null || isWork(f.last, false)) || !(f.today === null || isWork(f.today, true)) || !Array.isArray(f.days)) return false;
	let before = '';
	return f.days.every((x: unknown) => {
		if (!isWork(x, true) || (x as { day: string }).day <= before) return false;
		before = (x as { day: string }).day;
		return true;
	});
}
