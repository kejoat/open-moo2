// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of the last 24 hours (#2505). A daily task pushes them to the branch site-stats, which holds nothing else; the build reads them
// from there, so they never wait for main. Without that branch, or when its file is not as expected, the committed copy day-stats.json is shown.
import { execFileSync } from 'node:child_process';
import copy from './day-stats.json';
import { isDayStats, type DayStats } from '../lib/day-stats-rules';

function newest(): DayStats {
	for (const ref of ['refs/remotes/origin/site-stats', 'refs/heads/site-stats']) {
		try {
			const text = execFileSync('git', ['show', `${ref}:site-stats.json`], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'], windowsHide: true });
			const data: unknown = JSON.parse(text);
			if (isDayStats(data) && data.at >= copy.at) return data;
			console.warn(`day-stats: ${ref} is older than the committed copy or not as expected, it is not used`);
		} catch {
			// this branch is not here (a shallow copy of the repository): the next one, then the committed copy
		}
	}
	return copy as DayStats;
}

export const STATS: DayStats = newest();
