// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Website of OpenMOO2 (issue #64): Astro Starlight, English at /, German at /de/, served from GitHub Pages under
// https://kejoat.github.io/open-moo2/ (hence `base`). Look: round 3 mockup 02 "Navy Iso Regions" (website-plan.md).
import { defineConfig } from 'astro/config';
import starlight from '@astrojs/starlight';
import starlightLinksValidator from 'starlight-links-validator';
import data from './src/data/sections.json' with { type: 'json' };
import register from './src/data/fixes.json' with { type: 'json' };

const REPO = 'https://github.com/kejoat/open-moo2';

// The entries of the page "Bug fixes" come from a component (Fixes.astro), whose anchors the link checker does not see.
// Links to exactly these names are right; any other name still stops the build.
const fixAnchors = register.fixes.flatMap((f) => ['', '/de'].map((lang) => `/open-moo2${lang}/remake/bug-fixes/#${f.id}`));

// Sidebar: the home page, then one group per section that has pages, in map order (src/data/sections.json).
// Sidebar.astro adds the ring headings and the planned sections; `collapsed` keeps only the current group open.
const sidebar = [
	{ label: 'Home', translations: { de: 'Startseite' }, link: '/' },
	...data.sections
		.filter((s) => s.pages.length > 0)
		.map((s) => ({ label: s.en.title, translations: { de: s.de.title }, collapsed: true, items: s.pages })),
];

export default defineConfig({
	site: 'https://kejoat.github.io',
	base: '/open-moo2',
	trailingSlash: 'always',
	integrations: [
		starlight({
			title: 'OpenMOO2',
			description:
				'OpenMOO2: an open-source remake of the 1996 DOS strategy game, played with your own copy of the original.',
			defaultLocale: 'root',
			locales: {
				root: { label: 'English', lang: 'en' },
				de: { label: 'Deutsch', lang: 'de' },
			},
			favicon: '/favicon.svg',
			social: [{ icon: 'github', label: 'GitHub', href: REPO }],
			editLink: { baseUrl: `${REPO}/edit/main/website/` },
			customCss: [
				// self-hosted variable fonts (SIL OFL 1.1): Space Grotesk headings, IBM Plex Sans text, Fira Code code
				'@fontsource-variable/space-grotesk/wght.css',
				'@fontsource-variable/ibm-plex-sans/wght.css',
				'@fontsource-variable/ibm-plex-sans/wght-italic.css',
				'@fontsource-variable/fira-code/wght.css',
				'./src/styles/sky.css',
				'./src/styles/moo2.css',
				'./src/styles/home.css',
			],
			components: {
				Header: './src/components/Header.astro',
				PageFrame: './src/components/PageFrame.astro',
				Sidebar: './src/components/Sidebar.astro',
				Hero: './src/components/Hero.astro',
				Footer: './src/components/Footer.astro',
				ThemeProvider: './src/components/ThemeProvider.astro',
				ThemeSelect: './src/components/ThemeSelect.astro',
				LanguageSelect: './src/components/LanguageSelect.astro',
				MobileMenuToggle: './src/components/MobileMenuToggle.astro',
				MobileMenuFooter: './src/components/MobileMenuFooter.astro',
			},
			sidebar,
			plugins: [starlightLinksValidator({ errorOnInconsistentLocale: true, exclude: fixAnchors })],
		}),
	],
});
