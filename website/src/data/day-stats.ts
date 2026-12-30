// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of the last 24 hours (#2505), of every single day (#2510), of the AI agents (#2511) and of the day so far (#2521). A task pushes them three times a day to the branch site-stats, which holds nothing else;
// the build reads them from there, so they never wait for main. Without that branch, or when a file is missing or not as expected, the committed copies
// day-stats.json, day-stats-days.json, day-stats-agents.json and day-stats-today.json are shown.
import { execFileSync } from 'node:child_process';
import copy from './day-stats.json';
import daysCopy from './day-stats-days.json';
import agentsCopy from './day-stats-agents.json';
import todayCopy from './day-stats-today.json';
import { isAgentsFile, isDaysFile, isDayStats, isTodayFile, type AgentsFile, type DaysFile, type DayStats, type TodayFile } from '../lib/day-stats-rules';

/** The newest good version of a file; newer = it is not older than the committed copy. */
function newest<T>(file: string, own: T, good: (data: unknown) => data is T, newer: (data: T) => boolean): T {
	for (const ref of ['refs/remotes/origin/site-stats', 'refs/heads/site-stats']) {
		try {
			const text = execFileSync('git', ['show', `${ref}:${file}`], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'], windowsHide: true, maxBuffer: 2 ** 26 });
			const data: unknown = JSON.parse(text);
			if (good(data) && newer(data)) return data;
			console.warn(`day-stats: ${file} of ${ref} is older than the committed copy or not as expected, it is not used`);
		} catch {
			// this branch or file is not here (a shallow copy of the repository): the next one, then the committed copy
		}
	}
	return own;
}

export const STATS: DayStats = newest('site-stats.json', copy as DayStats, isDayStats, (d) => d.at >= copy.at);
export const DAYS: DaysFile = newest('site-days.json', daysCopy as DaysFile, isDaysFile, (d) => d.days.length >= daysCopy.days.length);
export const AGENTS: AgentsFile = newest('site-agents.json', agentsCopy as AgentsFile, isAgentsFile, (d) => d.days.length >= agentsCopy.days.length);
export const TODAY: TodayFile = newest('site-today.json', todayCopy as TodayFile, isTodayFile, (d) => d.at >= todayCopy.at);
