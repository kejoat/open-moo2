// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the file with the numbers of the last 24 hours may hold (#2505): numbers, one time and the neutral machine names, nothing else.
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

const MACHINES = ['pc1', 'pc2', 'laptop', 'runner1', 'runner2', 'server'];
/** Shape of a part: 'n' a number, '?' a number or null, 14 or 24 a list of that length, an object its fields. */
type Shape = 'n' | '?' | 14 | 24 | { [field: string]: Shape };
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
	if (!Array.isArray(d.machines) || d.machines.length !== MACHINES.length) return false;
	return d.machines.every((m: unknown, i: number) => {
		if (typeof m !== 'object' || m === null) return false;
		const { name, ...rest } = m as Record<string, unknown>;
		return name === MACHINES[i] && fits(rest, MACHINE);
	});
}
