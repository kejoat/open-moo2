// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
import { base } from 'astro:config/client';

/** Site base path without trailing slash, e.g. "/open-moo2" (set by `base` in astro.config.mjs). */
export const BASE: string = base.replace(/\/$/, '');

/** Strips the base path from a URL pathname: "/open-moo2/de/x/" -> "/de/x/". */
export function withoutBase(pathname: string): string {
	return pathname.startsWith(BASE) ? pathname.slice(BASE.length) || '/' : pathname;
}

/** Link to a page of this site in the given language: page("de", "/about/legal/"). */
export function page(lang: string, path: string): string {
	return `${BASE}${lang === 'de' ? '/de' : ''}${path}`;
}
