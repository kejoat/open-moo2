// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Site data shared by the components: sections (src/data/sections.json), project status, small UI texts.
import data from './sections.json';
import { ISSUES } from './status';
import { milestoneState } from '../lib/issue-rules';

export type Lang = 'en' | 'de';
export const langOf = (l: string | undefined): Lang => (l === 'de' ? 'de' : 'en');

export interface Section {
	slot: string;
	ring: number;
	en: { title: string; blurb: string };
	de: { title: string; blurb: string };
	pages: string[];
}
export const SECTIONS: Section[] = data.sections;
export const RINGS: { en: string; de: string }[] = data.rings;
export const DEFAULT_SECTION: string = data.default;
export const REPO = 'https://github.com/kejoat/open-moo2';

export type State = 'done' | 'mostly' | 'partly' | 'open';
export const STATE_LABEL: Record<State, Record<Lang, string>> = {
	done: { en: 'Done', de: 'Fertig' },
	mostly: { en: 'Mostly done', de: 'Größtenteils' },
	partly: { en: 'Partly done', de: 'Teilweise' },
	open: { en: 'Open', de: 'Offen' },
};

/**
 * Remake milestones toward 1.0, as in docs/roadmap/README.md. `rest`: the issues that are left; when the last one is
 * closed, the milestone is done by itself (#635). M10 has none: 1.0 is finished when it is released.
 */
const WRITTEN: { id: string; en: string; de: string; state: State; rest?: number[] }[] = [
	{ id: 'M0', en: 'Skeleton and importer', de: 'Grundgerüst und Import', state: 'done' },
	{ id: 'M1', en: 'Comparison tooling', de: 'Vergleichswerkzeuge', state: 'done' },
	{ id: 'M2', en: 'Asset viewer', de: 'Datenbetrachter', state: 'done' },
	{ id: 'M3', en: 'Read-only game from a save', de: 'Spielstand ansehen', state: 'done' },
	{ id: 'M4', en: 'Economy', de: 'Wirtschaft', state: 'done' },
	{ id: 'M5', en: 'Saves', de: 'Spielstände', state: 'done' },
	{ id: 'M6', en: 'New game and galaxy generator', de: 'Neues Spiel und Galaxie', state: 'done' },
	{ id: 'M7', en: 'Ships and combat', de: 'Schiffe und Kampf', state: 'mostly', rest: [227, 252] },
	{ id: 'M8', en: 'Remaining rules', de: 'Restliche Regeln', state: 'done' },
	{ id: 'M9', en: 'Classic AI', de: 'Klassische KI', state: 'mostly', rest: [410] },
	{ id: 'M10', en: 'Release work for 1.0', de: 'Arbeit an Version 1.0', state: 'partly' },
];
export const MILESTONES = WRITTEN.map((m) => ({ ...m, state: milestoneState<State>(m.state, m.rest, ISSUES) }));
