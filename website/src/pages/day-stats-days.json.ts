// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of every day as a file of this site (#2510): the statistics page reads it when a day or a longer time is chosen.
import { AGENTS, DAYS, STATS } from '../data/day-stats';
import { pageDays } from '../lib/day-stats-view';

export const GET = () => new Response(JSON.stringify(pageDays(DAYS, STATS, AGENTS)), { headers: { 'Content-Type': 'application/json' } });
