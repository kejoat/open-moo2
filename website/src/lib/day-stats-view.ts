// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The statistics page as HTML text (#2505, #2510, #2511, #2521): the last 24 hours, one day, or many days added up. The build makes the first picture with it and the
// browser every other one, so both always look the same. Everything in it is a number, a neutral machine name, a checked
// name of an AI model or a text of this file.
import type { Agent, AgentsFile, Day, DaysFile, DayStats, TodayFile, Work } from './day-stats-rules';
import { nextDay } from './day-stats-rules.ts';
import { SIGNS } from './maker-signs.ts';

type Num = number | null;
export type Lang = 'en' | 'de';
export const RANGES = ['7d', '30d', 'all'] as const;
export type Range = (typeof RANGES)[number];
/** '24h', 'today', 'yesterday', a longer time, a day like 2026-12-24 or a time like 2026-12-20..2026-12-24. */
export type Choice = '24h' | 'today' | 'yesterday' | Range | (string & {});
/** ownDays: on how many days waiting and building on our own machines were measured */
interface Minutes { windows: Num; landing: Num; wait: Num; build: Num; ownDays: number }
/** What the browser gets: the finished days, the day so far and when it was counted, the memory of the machines. */
export interface PageDays {
	days: (Day & { agents: Work | null })[];
	today: PageDays['days'][number] | null;
	todayAt: string;
	memory: Record<string, Num>;
}
type PageDay = PageDays['days'][number];

const HOUR = 3_600_000;
const ZONE = 'Europe/Vienna';
/** From this many days on, tables and charts show weeks. */
const WEEKS_FROM = 41;
const TREND = 14;

// --- numbers -------------------------------------------------------------------------------------------------------------------------------------

/** The middle value, as the daily task counts it; null for none. */
export const median = (v: number[]): Num => (v.length ? [...v].sort((a, b) => a - b)[Math.floor(v.length / 2)]! : null);
/** The average of the values that are there; null for none. */
export const mean = (v: Num[]): Num => {
	const there = v.filter((x): x is number => x !== null);
	return there.length ? there.reduce((a, b) => a + b, 0) / there.length : null;
};
/** Adds up equal objects of numbers, also nested ones; what is null is left out, all null gives null. */
export function sum<T>(parts: (T | null)[]): T | null {
	const there = parts.filter((x): x is NonNullable<typeof x> => x !== null) as T[];
	if (!there.length) return null;
	if (typeof there[0] === 'number') return (there as number[]).reduce((a, b) => a + b, 0) as T;
	return Object.fromEntries(Object.keys(there[0] as object).map((k) => [k, sum(there.map((x) => (x as Record<string, unknown>)[k] ?? null))])) as T;
}

/** The models of many days in one list, the most tasks first; null when none of the days was read. */
export function sumAgents(days: (Agent[] | null)[]): Agent[] | null {
	if (days.every((d) => d === null)) return null;
	const out = new Map<string, Agent>();
	for (const r of days.flatMap((d) => d ?? [])) {
		const o = out.get(r.model);
		out.set(r.model, o ? { ...o, tasks: o.tasks + r.tasks, helpers: o.helpers + r.helpers, hours: o.hours + r.hours, good: o.good + r.good, checked: o.checked + r.checked } : r);
	}
	return [...out.values()].sort((a, b) => b.tasks - a.tasks || (a.model < b.model ? -1 : 1));
}

/** The work of many days as one; days without a counting are left out. */
export function sumWork(days: (Work | null)[]): Work | null {
	const there = days.filter((d): d is Work => d !== null);
	if (!there.length) return null;
	return { rows: sumAgents(there.map((d) => d.rows))!, kinds: sum(there.map((d) => d.kinds)), minutes: there.flatMap((d) => d.minutes), most: Math.max(...there.map((d) => d.most)) };
}

/** The seven models with the most tasks and the rest as one row, a single one under its own name; models = how many of them a row stands for. */
export function topAgents(rows: Agent[]): (Agent & { models: number })[] {
	const known = rows.filter((r) => r.provider !== 'other').sort((a, b) => b.tasks - a.tasks);
	const named = known.slice(0, rows.length === 8 ? 8 : 7);
	const rest = rows.filter((r) => !named.includes(r));
	const top = named.map((r) => ({ ...r, models: 1 }));
	if (rest.length) top.push({ ...sumAgents([rest.map((r) => ({ ...r, model: 'other' }))])![0]!, provider: 'other', models: rest.length });
	return top;
}

/** The days of a longer time, newest last. */
export const daysOf = <T>(days: T[], range: Range): T[] => (range === 'all' ? days : days.slice(range === '7d' ? -7 : -30));

/** The typical minutes in these days: the middle one of all single builds. */
const minutesOf = (days: Day[]): Minutes => ({
	windows: median(days.flatMap((d) => d.builds?.windows ?? [])), landing: median(days.flatMap((d) => d.builds?.landing ?? [])),
	wait: median(days.flatMap((d) => d.own?.wait ?? [])), build: median(days.flatMap((d) => d.own?.build ?? [])), ownDays: days.filter((d) => d.own).length,
});

/** Puts the files of the task together for the browser. A day so far that is older than the finished days is left out. */
export function pageDays(file: DaysFile, stats: DayStats, agents: AgentsFile, today: TodayFile | null): PageDays {
	const work = new Map([...agents.days, ...(agents.today ? [agents.today] : [])].map(({ day, ...w }) => [day, w]));
	const withWork = (d: Day) => ({ ...d, agents: work.get(d.day) ?? null });
	return {
		days: file.days.map(withWork),
		today: today && today.day.day === nextDay(file.days.at(-1)!.day) ? withWork(today.day) : null,
		todayAt: today?.at ?? '',
		memory: Object.fromEntries(stats.machines.map((m) => [m.name, m.memory_all])),
	};
}

/** The choice an address like #7d, #2026-12-24 or #2026-12-20..2026-12-24 means; everything unknown is the last 24 hours. first, last: the days there are. */
export function choiceOf(hash: string, first: string, last: string, today: boolean): Choice {
	const word = hash.replace(/^#/, '');
	if ((RANGES as readonly string[]).includes(word) || word === 'yesterday' || (word === 'today' && today)) return word;
	const days = /^(\d{4}-\d\d-\d\d)(?:\.\.(\d{4}-\d\d-\d\d))?$/.exec(word);
	if (!days) return '24h';
	const [a, b] = [days[1]!, days[2] ?? days[1]!];
	return a >= first && a <= b && b <= last && [a, b].every((d) => !Number.isNaN(Date.parse(d))) ? (a === b ? a : word) : '24h';
}

/** The days a choice means; nothing for a choice that is not there. */
function chosen(p: PageDays, choice: Choice): PageDay[] {
	if ((RANGES as readonly string[]).includes(choice)) return daysOf(p.days, choice as Range);
	if (choice === 'today') return p.today ? [p.today] : [];
	if (choice === 'yesterday') return p.days.slice(-1);
	const [a, b] = choice.split('..');
	return withToday(p).filter((d) => d.day >= a! && d.day <= (b ?? a!));
}
const withToday = (p: PageDays): PageDay[] => (p.today ? [...p.days, p.today] : p.days);

/** The start of a day in Vienna. */
export function midnight(day: string): number {
	const utc = Date.parse(`${day}T00:00:00Z`);
	const there = new Intl.DateTimeFormat('en-GB', { hour: '2-digit', hourCycle: 'h23', timeZone: ZONE });
	return [utc - HOUR, utc - 2 * HOUR].find((t) => Number(there.format(t)) === 0) ?? utc;
}

/** Many days in columns: each day, or weeks from Monday to Sunday when there are too many. */
export function columns(days: PageDay[]): PageDay[][] {
	if (days.length < WEEKS_FROM) return days.map((d) => [d]);
	const out: PageDay[][] = [];
	for (const d of days) {
		if (!out.length || new Date(`${d.day}T00:00:00Z`).getUTCDay() === 1) out.push([]);
		out.at(-1)!.push(d);
	}
	return out;
}

/** The days of the two charts for one chosen day: 14 of them, the newest ones when the day is among them. */
export function around(days: PageDay[], day: string): PageDay[] {
	const at = days.findIndex((d) => d.day === day);
	const last = Math.max(0, days.length - TREND);
	const from = at >= last ? last : Math.max(0, at - TREND / 2);
	return days.slice(from, from + TREND);
}

// --- the page ------------------------------------------------------------------------------------------------------------------------------------

interface Column { name: string; label: string; thin?: boolean; /** hidden on a phone */ tight?: boolean }
interface Row { name: string; cells: Num[] | null; cpu: Num; memory: Num; memory_all: Num }
interface Bar { name: string; solved: Num; new: Num; commits: Num; /** tasks of the AI agents by maker */ ai: Record<string, number> | null; on?: boolean }
interface View {
	title: string; when: string;
	git: PageDay['git']; perDay: boolean; issues: Omit<NonNullable<PageDay['issues']>, 'dropped'> | null; builds: Omit<NonNullable<Day['builds']>, 'windows' | 'landing'> | null; minutes: Minutes;
	by: 'hour' | 'day' | 'week'; columns: Column[]; rows: Row[]; bars: Bar[]; barsBy: 'day' | 'week';
	/** on how many of the days shown the agents and the kinds of their tasks were counted */
	work: Work | null; workDays: number; kindDays: number;
	/** how many days are shown, and how many of them know the steps of the builds */
	days: number; stepDays: number;
}

const texts = (lang: Lang) => (en: string, de: string) => (lang === 'de' ? de : en);
const localeOf = (lang: Lang) => (lang === 'de' ? 'de-AT' : 'en-GB');
/** A day as text; days have no hour, so they are written without a time zone. */
const dayText = (day: string, lang: Lang, how: Intl.DateTimeFormatOptions) => new Intl.DateTimeFormat(localeOf(lang), { ...how, timeZone: 'UTC' }).format(Date.parse(`${day}T12:00:00Z`));
const short = (day: string, lang: Lang) => dayText(day, lang, { day: 'numeric', month: 'short' });
const hourAt = (ms: number) => Number(new Intl.DateTimeFormat('en-GB', { hour: '2-digit', hourCycle: 'h23', timeZone: ZONE }).format(ms));
const hourColumns = (start: number, count: number): Column[] =>
	Array.from({ length: count }, (_, i) => hourAt(start + i * HOUR)).map((h, i) => ({ name: `${h}:00`, label: String(h), thin: i % 3 !== 0 }));

/** The last 24 hours. The charts show the newest finished days, with the same numbers as the choice of such a day. */
export function viewOfStats(s: DayStats, p: PageDays, work: Work | null, lang: Lang): View {
	const t = texts(lang);
	const end = Date.parse(s.at);
	const when = new Intl.DateTimeFormat(localeOf(lang), { dateStyle: 'long', timeStyle: 'short', timeZone: ZONE }).format(end);
	return {
		title: t('The last 24 hours', 'Die letzten 24 Stunden'),
		when: `${t('The 24 hours to', 'Die 24 Stunden bis')} <time datetime="${s.at}">${when}</time> ${t('(Vienna time). Measured three times a day.', '(Wiener Zeit). Dreimal am Tag gemessen.')}`,
		git: s.git, perDay: false, issues: s.issues, builds: s.builds,
		minutes: { windows: s.builds?.windows_minutes ?? null, landing: s.builds?.landing_minutes ?? null, wait: s.own?.wait_minutes ?? null, build: s.own?.build_minutes ?? null, ownDays: 1 },
		by: 'hour', columns: hourColumns(end - 24 * HOUR, 24),
		rows: s.machines.map((m) => ({ name: m.name, cells: m.hours, cpu: m.cpu, memory: m.memory, memory_all: m.memory_all })),
		bars: p.days.slice(-TREND).map((d) => barOf([d], short(d.day, lang))),
		barsBy: 'day', days: 1, stepDays: 1, work, workDays: 1, kindDays: 1,
	};
}

/** The makers in the order of the stacks and of their key. */
const MAKERS = ['anthropic', 'openai', 'google', 'mistral', 'other'];
const all = (k: { feature: number; bug: number; other: number } | undefined): Num => (k ? k.feature + k.bug + k.other : null);
const barOf = (days: PageDay[], name: string, on = false): Bar => {
	const issues = sum(days.map((d) => d.issues));
	const work = sumWork(days.map((d) => d.agents));
	const ai = work && Object.fromEntries(MAKERS.map((m) => [m, work.rows.filter((r) => r.provider === m).reduce((s, r) => s + r.tasks, 0)]));
	return { name, solved: all(issues?.solved), new: all(issues?.new), commits: sum(days.map((d) => d.git))?.main ?? null, ai, on };
};

/** One day or a longer time. */
export function viewOfDays(p: PageDays, choice: Choice, lang: Lang): View {
	const t = texts(lang);
	const days = chosen(p, choice);
	if (!days.length) throw new Error(`no days for ${choice}`);
	const single = days.length === 1 ? days[0] : undefined;
	const cols = columns(days);
	const weeks = cols.length < days.length;
	const git = sum(days.map((d) => d.git));
	const issues = sum(days.map((d) => d.issues));
	const machine = (days_: PageDay[], name: string) => days_.map((d) => d.machines.find((m) => m.name === name)!);
	const first = days[0]!.day;
	const last = days.at(-1)!.day;
	const parts = days.filter((d) => !d.git || !d.issues || !d.builds).length;
	const gap = parts ? ` ${t(`Some numbers are missing for ${parts} of ${days.length} days.`, `Für ${parts} von ${days.length} Tagen fehlen einzelne Zahlen.`)}` : '';
	const span = new Intl.DateTimeFormat(localeOf(lang), { dateStyle: 'long', timeZone: 'UTC' }).formatRange(Date.parse(`${first}T12:00:00Z`), Date.parse(`${last}T12:00:00Z`));
	const open = p.today && days.includes(p.today) ? new Intl.DateTimeFormat(localeOf(lang), { timeStyle: 'short', timeZone: ZONE }).format(Date.parse(p.todayAt)) : '';
	const every = Math.ceil(cols.length / (weeks ? 12 : 31));
	const start = midnight(first);
	return {
		title: single
			? dayText(first, lang, { dateStyle: 'long' })
			: ({ '7d': t('The last 7 days', 'Die letzten 7 Tage'), '30d': t('The last 30 days', 'Die letzten 30 Tage'), all: t('The whole project', 'Das ganze Projekt') }[choice as Range] ?? span),
		when: single
			? `${dayText(first, lang, { weekday: 'long' })}, ${open ? t(`the day so far, up to ${open} (Vienna time).`, `der Tag bis ${open} (Wiener Zeit).`) : t('the whole day (Vienna time).', 'der ganze Tag (Wiener Zeit).')}`
			: `${span}, ${t(
					`${days.length} ${open ? `days, the last one up to ${open}` : 'whole days'} (Vienna time). Counts are added up; processor use and active branches are averages.`,
					`${days.length} ${open ? `Tage, der letzte bis ${open}` : 'ganze Tage'} (Wiener Zeit). Anzahlen sind zusammengezählt; Auslastung und aktive Branches sind Mittelwerte.`,
				)}${gap}`,
		git: git && { ...git, branches: Math.round(mean(days.map((d) => d.git?.branches ?? null))!) },
		perDay: !single,
		issues: issues && { ...issues, goal: days.at(-1)!.issues?.goal ?? { open: NaN, done: NaN } },
		builds: sum(days.map((d) => {
			if (!d.builds) return null;
			const { windows: _windows, landing: _landing, ...numbers } = d.builds; // the lists are for minutesOf
			return numbers;
		})),
		minutes: minutesOf(days),
		days: days.length, stepDays: days.filter((d) => d.builds?.steps && d.builds.jobs).length,
		by: single ? 'hour' : weeks ? 'week' : 'day',
		columns: single
			? hourColumns(start, Math.round((midnight(new Date(Date.parse(`${first}T00:00:00Z`) + 24 * HOUR).toISOString().slice(0, 10)) - start) / HOUR))
			: cols.map((c, i) => ({
					name: weeks ? `${short(c[0]!.day, lang)} – ${short(c.at(-1)!.day, lang)}` : short(c[0]!.day, lang),
					label: i % every ? '' : weeks || cols.length < 11 ? short(c[0]!.day, lang) : String(Number(c[0]!.day.slice(8))),
					tight: i % 3 !== 0,
				})),
		rows: single
			? single.machines.map((m) => ({ ...m, cells: m.hours, memory_all: p.memory[m.name] ?? null }))
			: machineRows(),
		bars: single
			? around(withToday(p), first).map((d) => barOf([d], short(d.day, lang), d === single))
			: cols.map((c) => barOf(c, weeks ? `${short(c[0]!.day, lang)} – ${short(c.at(-1)!.day, lang)}` : short(c[0]!.day, lang))),
		barsBy: weeks ? 'week' : 'day',
		work: sumWork(days.map((d) => d.agents)),
		workDays: days.filter((d) => d.agents).length, kindDays: days.filter((d) => d.agents?.kinds).length,
	};

	/** The machines over many days: the average of each column, the average of all days, the highest memory. */
	function machineRows(): Row[] {
		return days[0]!.machines.map(({ name }) => {
			const memory = machine(days, name).map((m) => m.memory).filter((x): x is number => x !== null);
			const average = (of: PageDay[]) => {
				const v = mean(machine(of, name).map((m) => m.cpu));
				return v === null ? null : Math.round(v);
			};
			return { name, cells: cols.map(average), cpu: average(days), memory: memory.length ? Math.max(...memory) : null, memory_all: p.memory[name] ?? null };
		});
	}
}

/** The inside of the page for a view. */
export function html(v: View, lang: Lang): string {
	const t = texts(lang);
	const missing = (x: number | null | undefined): x is null | undefined => x === null || x === undefined || Number.isNaN(x);
	const n = (x: number | null | undefined) => (missing(x) ? '–' : x.toLocaleString(localeOf(lang)));
	const unit = (x: number | null | undefined, u: string) => (missing(x) ? '–' : `${n(x)} ${u}`);
	const { git, issues, builds } = v;

	const goal = issues && !missing(issues.goal.done) ? Math.floor((100 * issues.goal.done) / Math.max(1, issues.goal.done + issues.goal.open)) : null;
	const tiles: { name: string; value: string; more: string; bar?: Num }[] = [
		{ name: t('Bugs solved', 'Fehler behoben'), value: n(issues?.solved.bug), more: `${n(issues?.new.bug)} ${t('new found', 'neu gefunden')}` },
		{ name: t('Features finished', 'Funktionen fertig'), value: n(issues?.solved.feature), more: `${n(issues?.new.feature)} ${t('new added', 'neu dazu')}` },
		{ name: t('Other tasks done', 'Anderes erledigt'), value: n(issues?.solved.other), more: `${n(issues?.new.other)} ${t('new', 'neu')}` },
		{ name: t('Commits on main', 'Commits auf main'), value: n(git?.main), more: `${n(git?.written)} ${t('newly written', 'neu geschrieben')}` },
		{ name: t('Active branches', 'Aktive Branches'), value: n(git?.branches), more: v.perDay ? t('a day on average', 'pro Tag im Mittel') : t('with new commits', 'mit neuen Commits') },
		{
			name: t('Lines on main', 'Zeilen auf main'), value: git ? `+${n(git.added)}` : '–',
			// a file changed on two days would count twice
			more: `−${n(git?.removed)}` + (v.perDay ? ` ${t('removed', 'entfernt')}` : `, ${n(git?.files)} ${t('files', 'Dateien')}`),
		},
		{ name: t('Batches passed', 'Pakete bestanden'), value: n(builds?.landed), more: `${n(builds?.failed)} ${t('failed the final test', 'im Schlusstest gescheitert')}` },
		{ name: t('Tasks finished', 'Aufgaben erledigt'), value: unit(goal, '%'), more: `${n(issues?.goal.open)} ${t('still open', 'noch offen')}`, bar: goal },
	];

	/** Behind a name: only some of the days have this number. */
	const covered = (days: number) => (days < v.days ? ` (${t(`${days} of ${v.days} days`, `${days} von ${v.days} Tagen`)})` : '');
	const splits: { name: string; parts: { name: string; value: number }[] }[] = [];
	if (builds?.jobs)
		splits.push({
			name: t('For what', 'Wofür'),
			parts: [
				{ name: t('single branches', 'einzelne Branches'), value: builds.kinds.branch },
				{ name: t('joined batches', 'gebündelte Pakete'), value: builds.kinds.joined },
				{ name: t('final tests', 'Schlusstests'), value: builds.kinds.landing },
				{ name: t('proof of new tests', 'Nachweis neuer Tests'), value: builds.kinds.proof },
				{ name: t('other', 'anderes'), value: builds.kinds.other },
			],
		});
	if (builds?.jobs && builds.steps)
		splits.push({
			name: t('Which step', 'Welcher Schritt') + covered(v.stepDays),
			parts: [
				{ name: t('compile, Windows', 'Übersetzen, Windows'), value: builds.steps.windows },
				{ name: t('compile, Linux', 'Übersetzen, Linux'), value: builds.steps.linux },
				{ name: t('tests', 'Tests'), value: builds.steps.test },
				{ name: t('other', 'anderes'), value: builds.steps.other },
			],
		});
	const share = (x: number, parts: { value: number }[]) => Math.round((100 * x) / (parts.reduce((s, p) => s + p.value, 0) || 1));
	const facts: [string, string][] = [
		[t('Windows build with tests', 'Windows-Build mit Tests'), unit(v.minutes.windows, 'min')],
		[t('Final test of a batch', 'Schlusstest eines Pakets'), unit(v.minutes.landing, 'min')],
		[t('Own machines: wait / build', 'Eigene Rechner: warten / bauen') + (v.minutes.ownDays ? covered(v.minutes.ownDays) : ''), `${n(v.minutes.wait)} / ${unit(v.minutes.build, 'min')}`],
		[
			t('Branch builds: passed / failed / stopped', 'Branch-Builds: bestanden / fehlgeschlagen / gestoppt'),
			`${n(builds?.result.green)} / ${n(builds?.result.red)} / ${n(builds?.result.stopped)}`,
		],
	];

	const cell = (value: Num, where: string) =>
		`<td class="ds-cell${value === null ? ' ds-none' : ''}" style="--v:${value ?? 0}%" title="${where}: ${unit(value, '%')}"><span${value === null ? '' : ' class="sr-only"'}>${unit(value, '%')}</span></td>`;
	const row = (r: Row) => {
		// only the average of a day is known: one wide field in its colour
		const cells = r.cells
			? r.cells.map((x, i) => cell(x, `${r.name}, ${v.columns[i]?.name ?? ''}`)).join('')
			: `<td class="ds-cell ds-whole${r.cpu === null ? ' ds-none' : ''}" colspan="${v.columns.length}" style="--v:${r.cpu ?? 0}%"><span>${
					r.cpu === null ? t('not measured', 'nicht gemessen') : t('only the average of the day', 'nur das Mittel des Tages')
				}</span></td>`;
		return `<tr><th scope="row">${r.name}</th>${cells}<td class="ds-num">${unit(r.cpu, '%')}</td><td class="ds-num">${n(r.memory)} / ${unit(r.memory_all, 'GB')}</td></tr>`;
	};
	const by = { hour: t('by hour', 'pro Stunde'), day: t('by day', 'pro Tag'), week: t('by week', 'pro Woche') }[v.by];

	const titleOf = (series: { name: string; values: Num[] }[], i: number) => series.map((s) => `${n(s.values[i])} ${s.name}`).join(', ');
	/** One column for each time; stacked: the series lie on top of each other in one column, coloured by their class. */
	const trend = (title: string, series: { name: string; values: Num[]; colour?: string }[], stacked = false) => {
		const total = (i: number) => series.reduce((s, x) => s + (x.values[i] ?? 0), 0);
		const top = Math.max(1, ...(stacked ? v.bars.map((_, i) => total(i)) : series.flatMap((s) => s.values.map((x) => x ?? 0))));
		const step = Math.ceil(v.bars.length / 5);
		const on = v.bars.findIndex((b) => b.on);
		// a name under every few columns and under the chosen one; none close to that, they would touch on a phone
		const named = (i: number) => i === on || ((v.bars.length - 1 - i) % step === 0 && (on < 0 || Math.abs(i - on) > 2));
		const items = v.bars.map((b, i) => {
			const text = `${b.name}: ${titleOf(series, i)}`;
			const parts = series.map((s, k) => (stacked && !s.values[i] ? '' : `<i class="${s.colour ?? `c${k + 1}`}" style="height:${(100 * (s.values[i] ?? 0)) / (stacked ? total(i) : top)}%"></i>`)).join('');
			const cols = stacked ? `<span class="ds-stack" style="height:${(100 * total(i)) / top}%">${parts}</span>` : parts;
			return `<li${b.on ? ' class="ds-on"' : ''} title="${text}"><span class="ds-cols" aria-hidden="true">${cols}</span><span class="ds-day" aria-hidden="true">${
				named(i) ? b.name.split(' – ')[0] : ''
			}</span><span class="sr-only">${text}</span></li>`;
		});
		const key = series.length > 1 ? `<span class="ds-key">${series.map((s, k) => `<span><i class="${s.colour ?? `c${k + 1}`}"></i> ${s.name}</span>`).join('')}</span>` : '';
		return `<section class="ds-box ds-trend"><h2>${title}${key}<span class="ds-top">${t('highest', 'höchster Wert')} ${n(top)}</span></h2><ol>${items.join('')}</ol></section>`;
	};
	const { work } = v;
	const counted = work && v.workDays < v.days ? `<span class="ds-top">${t(`${v.workDays} of ${v.days} days`, `${v.workDays} von ${v.days} Tagen`)}</span>` : '';
	const notCounted = `<p class="ds-empty">${t('Not counted in this time.', 'In dieser Zeit nicht gezählt.')}</p>`;
	const agents = () => {
		const hint = t(
			'Tasks of the AI agents that work on this project, also those that an agent hands on to a helper. A task counts on the day it was started.',
			'Aufgaben der KI-Agenten, die an diesem Projekt arbeiten, auch jene, die ein Agent an einen Helfer weitergibt. Eine Aufgabe zählt an dem Tag, an dem sie begonnen wurde.',
		);
		const total = work ? work.rows.reduce((s, r) => s + r.tasks, 0) : null;
		const models = work?.rows.length;
		const head = `<h2 title="${hint}">${t('AI agents', 'KI-Agenten')}: ${unit(total, t('tasks', 'Aufgaben'))}, ${unit(models, models === 1 ? t('model', 'Modell') : t('models', 'Modelle'))}${counted}</h2>`;
		if (!work) return head + notCounted;
		if (!work.rows.length) return `${head}<p class="ds-empty">${t('No agent worked in this time.', 'In dieser Zeit hat kein Agent gearbeitet.')}</p>`;
		const top = topAgents(work.rows);
		const most = Math.max(1, ...top.map((r) => r.tasks));
		const line = (r: (typeof top)[number]) => {
			const maker = SIGNS[r.provider];
			const sign = maker?.path
				? `<svg class="ds-sign ${r.provider}" viewBox="0 0 24 24" role="img" aria-label="${maker.name}"><title>${maker.name}</title><path d="${maker.path}"/></svg>`
				: `<span class="ds-sign ds-letter ${maker ? r.provider : 'other'}" aria-hidden="true">${maker ? maker.name[0] : '+'}</span>`;
			const name = r.provider === 'other' ? `${t('other', 'andere')}${r.models > 1 ? ` (${r.models})` : ''}` : r.model;
			const hours = r.hours < 10 ? Math.round(r.hours * 10) / 10 : Math.round(r.hours);
			const good = r.checked ? `${Math.round((100 * r.good) / r.checked)} %` : '–';
			return [
				`<tr><th scope="row">${sign}${name}</th><td class="ds-share" aria-hidden="true"><i class="${r.provider}" style="--w:${(100 * r.tasks) / most}%"></i></td>`,
				`<td class="ds-num">${n(r.tasks)}</td><td class="ds-num">${unit(hours, 'h')}</td>`,
				`<td class="ds-num" title="${r.checked ? t(`${n(r.good)} of ${n(r.checked)} checked`, `${n(r.good)} von ${n(r.checked)} geprüften`) : t('none checked', 'keine geprüft')}">${good}</td></tr>`,
			].join('');
		};
		const accepted = t('share of the checked tasks that were accepted at the first check', 'Anteil der geprüften Aufgaben, die bei der ersten Prüfung angenommen wurden');
		return [
			`${head}<table><thead><tr><th scope="col"><span class="sr-only">${t('Model', 'Modell')}</span></th><td></td><th scope="col" class="ds-num">${t('Tasks', 'Aufgaben')}</th>`,
			`<th scope="col" class="ds-num">${t('Work', 'Arbeit')}</th><th scope="col" class="ds-num" title="${accepted}">${t('Accepted', 'Angenommen')}</th></tr></thead>`,
			`<tbody>${top.map(line).join('')}</tbody></table>`,
		].join('');
	};
	/** One bar cut into parts, with the share of each. */
	const split = (name: string, parts: { name: string; value: number }[], u: string) =>
		`<div class="ds-split"><h3>${name}</h3><div class="ds-bar" aria-hidden="true">${parts
			.map((p, i) => p.value && `<i class="c${i + 1}" style="flex-grow:${p.value}" title="${p.name}: ${unit(Math.round(p.value), u)} (${share(p.value, parts)} %)"></i>`)
			.filter(Boolean)
			.join('')}</div><ul>${parts.map((p, i) => `<li><i class="c${i + 1}"></i>${p.name} <b>${share(p.value, parts)} %</b></li>`).join('')}</ul></div>`;
	/** How the agents work: who does it, what it is, how long it takes. */
	const working = () => {
		const add = (f: (r: Agent) => number) => (work ? work.rows.reduce((s, r) => s + f(r), 0) : null);
		const hours = add((r) => r.hours);
		const checked = add((r) => r.checked);
		const hint = t('Hours in which the agents worked, all added up, without the waiting for builds.', 'Stunden, in denen die Agenten gearbeitet haben, alle zusammengezählt, ohne das Warten auf Builds.');
		const head = `<h2 title="${hint}">${t('AI work', 'KI-Arbeit')}: ${unit(hours === null ? null : Math.round(hours), t('hours', 'Stunden'))}${counted}</h2>`;
		if (!work) return head + notCounted;
		const tasks = add((r) => r.tasks)!;
		const helpers = add((r) => r.helpers)!;
		const { kinds } = work;
		const list: [string, string][] = [
			[t('Typical work for a task', 'Typische Arbeit für eine Aufgabe'), unit(median(work.minutes), 'min')],
			[t('Agents at work at the same time, at most', 'Agenten gleichzeitig an der Arbeit, höchstens'), n(work.most)],
			[t('Accepted at the first check', 'Bei der ersten Prüfung angenommen'), checked ? `${Math.round((100 * add((r) => r.good)!) / checked)} %` : '–'],
		];
		return [
			head,
			tasks ? split(t('Who', 'Wer'), [{ name: t('agents', 'Agenten'), value: tasks - helpers }, { name: t('helpers they started', 'Helfer, von ihnen gestartet'), value: helpers }], t('tasks', 'Aufgaben')) : '',
			kinds
				? split(t('Kind of task', 'Art der Aufgabe') + covered(v.kindDays), [
						{ name: t('code', 'Code'), value: kinds.coding },
						{ name: t('design', 'Entwurf'), value: kinds.design },
						{ name: t('security', 'Sicherheit'), value: kinds.security },
						{ name: t('routine', 'Routine'), value: kinds.routine },
						{ name: t('questions, other', 'Fragen, anderes'), value: kinds.other },
					], t('tasks', 'Aufgaben'))
				: '',
			`<dl>${list.map(([name, value]) => `<div><dt>${name}</dt><dd>${value}</dd></div>`).join('')}</dl>`,
		].join('');
	};
	// only makers that had a task in these columns
	const makers = MAKERS.filter((m) => v.bars.some((b) => b.ai?.[m]));
	const per = v.barsBy === 'week' ? t('per week', 'pro Woche') : t('per day', 'pro Tag');

	return [
		`<ul class="ds-tiles">${tiles
			.map((x) => `<li><span class="ds-name">${x.name}</span><strong>${x.value}</strong><span class="ds-more">${x.more}</span>${missing(x.bar) ? '' : `<i class="ds-goal" style="--w:${x.bar}%"></i>`}</li>`)
			.join('')}</ul>`,
		`<section class="ds-box ds-machines"><h2>${t('Machines: processor use', 'Rechner: Auslastung')} ${by}<span class="ds-scale" aria-hidden="true">0 % <i></i> 100 %</span></h2>`,
		`<table><thead><tr><th scope="col"><span class="sr-only">${t('Machine', 'Rechner')}</span></th>`,
		v.columns.map((c) => `<th scope="col" class="ds-h${c.thin ? ' ds-thin' : c.tight ? ' ds-tight' : ''}" title="${c.name}">${c.label || `<span class="sr-only">${c.name}</span>`}</th>`).join(''),
		`<th scope="col" class="ds-num">${t('Average', 'Mittel')}</th><th scope="col" class="ds-num">${t('Memory, peak', 'Speicher, Spitze')}</th></tr></thead>`,
		`<tbody>${v.rows.map(row).join('')}</tbody></table></section>`,
		`<section class="ds-box ds-builds"><h2>${t('Builds on servers', 'Builds auf Servern')}: ${unit(builds?.hours, t('machine hours', 'Rechnerstunden'))}, ${unit(builds?.jobs, t('jobs', 'Jobs'))}</h2>`,
		builds?.jobs === 0 ? `<p class="ds-empty">${t('No builds in this time.', 'Keine Builds in dieser Zeit.')}</p>` : '',
		...splits.map((b) => split(b.name, b.parts, 'h')),
		`<dl>${facts.map(([name, value]) => `<div><dt>${name}</dt><dd>${value}</dd></div>`).join('')}</dl></section>`,
		trend(`${t('Tasks', 'Aufgaben')} ${per}`, [
			{ name: t('solved', 'erledigt'), values: v.bars.map((b) => b.solved) },
			{ name: t('new', 'neu'), values: v.bars.map((b) => b.new) },
		]),
		trend(`${t('Commits on main', 'Commits auf main')} ${per}`, [{ name: 'Commits', values: v.bars.map((b) => b.commits) }]),
		`<div class="ds-low"><section class="ds-box ds-agents">${agents()}</section>`,
		trend(`${t('AI tasks', 'KI-Aufgaben')} ${per}`, makers.map((m) => ({ name: SIGNS[m]?.name ?? t('other', 'andere'), values: v.bars.map((b) => b.ai?.[m] ?? null), colour: m })), true),
		`<section class="ds-box ds-work">${working()}</section></div>`,
	].join('');
}
