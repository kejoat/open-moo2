// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The identifiers of the counting services for the pages, checked (#1897).
import raw from './counting.json';
import { readCounting, services } from '../lib/counting';

export const counting = readCounting(raw);
/** True when at least one service is switched on. */
export const countingOn = services(counting).length > 0;
