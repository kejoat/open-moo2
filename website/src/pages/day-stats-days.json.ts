// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of every day as a file of this site (#2510): the statistics page reads it when another time than the last 24 hours is chosen.
import { AGENTS, DAYS, STATS, TODAY } from '../data/day-stats';
import { pageDays } from '../lib/day-stats-view';

export const GET = () => new Response(JSON.stringify(pageDays(DAYS, STATS, AGENTS, TODAY)), { headers: { 'Content-Type': 'application/json' } });
