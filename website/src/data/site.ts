// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Site data shared by the components: sections (src/data/sections.json), project status, small UI texts.
import data from './sections.json';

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

/** Remake milestones toward 1.0: docs/roadmap/README.md, state of STATUS_DATE. Update both together. */
export const STATUS_DATE = '2026-12-16';
export const MILESTONES: { id: string; en: string; de: string; state: State }[] = [
	{ id: 'M0', en: 'Skeleton and importer', de: 'Grundgerüst und Import', state: 'done' },
	{ id: 'M1', en: 'Comparison tooling', de: 'Vergleichswerkzeuge', state: 'done' },
	{ id: 'M2', en: 'Asset viewer', de: 'Datenbetrachter', state: 'done' },
	{ id: 'M3', en: 'Read-only game from a save', de: 'Spielstand ansehen', state: 'mostly' },
	{ id: 'M4', en: 'Economy', de: 'Wirtschaft', state: 'done' },
	{ id: 'M5', en: 'Saves', de: 'Spielstände', state: 'mostly' },
	{ id: 'M6', en: 'New game and galaxy generator', de: 'Neues Spiel und Galaxie', state: 'mostly' },
	{ id: 'M7', en: 'Ships and combat', de: 'Schiffe und Kampf', state: 'partly' },
	{ id: 'M8', en: 'Remaining rules', de: 'Restliche Regeln', state: 'mostly' },
	{ id: 'M9', en: 'Classic AI', de: 'Klassische KI', state: 'partly' },
	{ id: 'M10', en: 'Release work for 1.0', de: 'Arbeit an Version 1.0', state: 'open' },
];
