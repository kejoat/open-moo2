// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The side menu and its button (#2509, MenuButton.astro). Beside the text ("docked") it is folded with `data-mo-menu="closed"` on <html>;
// ThemeProvider.astro sets that from the storage before the first paint. Over the page it is a popover: the browser itself opens it,
// and closes it with Escape and a click beside it.
const STORED = 'openmoo2-menu';
const root = document.documentElement;
const button = document.querySelector<HTMLButtonElement>('.mo-menu-button');
const menu = document.getElementById('starlight__sidebar');

if (button && menu) {
	const wide = matchMedia('(min-width: 50em)'); // the width at which Starlight puts the menu beside the text
	const docked = () => wide.matches && root.hasAttribute('data-has-sidebar');
	const over = () => menu.matches(':popover-open');
	const folded = () => root.dataset.moMenu === 'closed';

	/** Tells screen readers whether the menu is open; under an open menu the page cannot be reached with Tab. */
	const sync = () => {
		button.setAttribute('aria-expanded', String(docked() ? !folded() : over()));
		for (const e of document.querySelectorAll('.main-frame, .sl-skip-link')) e.toggleAttribute('inert', over());
	};

	/** Folds the menu beside the text away or back. */
	const fold = (closed: boolean) => {
		if (closed) root.dataset.moMenu = 'closed';
		else delete root.dataset.moMenu;
		sync();
	};
	/** The visitor folds it: what is read stays at its height in the window although the text wraps anew; kept for the next pages. */
	const choose = (closed: boolean) => {
		const top = document.querySelector('.header')?.getBoundingClientRect().bottom ?? 0;
		const parts = document.querySelectorAll('main :is(h1, h2, h3, h4, p, li, tr, figure, pre)');
		const read = scrollY > 0 ? [...parts].find((e) => e.getBoundingClientRect().bottom > top) : undefined;
		const before = read?.getBoundingClientRect().top ?? 0;
		fold(closed);
		if (read) scrollBy({ top: read.getBoundingClientRect().top - before, behavior: 'instant' });
		try {
			if (folded()) localStorage.setItem(STORED, 'closed');
			else localStorage.removeItem(STORED);
		} catch {
			// storage blocked: holds for this page only
		}
	};

	button.addEventListener('click', () => {
		if (!docked()) return; // the browser opens and closes the popover
		choose(!folded());
	});
	// Escape inside the menu beside the text or on its button; elsewhere it belongs to others (search, the box about counting)
	addEventListener('keydown', ({ key, target, defaultPrevented }) => {
		if (key !== 'Escape' || defaultPrevented || !docked() || folded()) return;
		if (target !== button && !menu.contains(target as Node)) return;
		button.focus();
		choose(true);
	});
	menu.addEventListener('toggle', () => {
		sync();
		// some browsers do not focus a clicked button, so the focus would be lost
		if (!over() && document.activeElement === document.body) button.focus();
	});
	// a chosen link closes the menu that lies over the page, also when it leads to this same page
	menu.addEventListener('click', (e) => {
		if (over() && !e.ctrlKey && !e.metaKey && !e.shiftKey && (e.target as Element).closest('a')) menu.hidePopover();
	});
	wide.addEventListener('change', sync);
	// back from the browser's memory: as it was left on the last page, never lying open over the page
	addEventListener('pageshow', ({ persisted }) => {
		if (!persisted) return;
		if (over()) menu.hidePopover();
		try {
			fold(localStorage.getItem(STORED) === 'closed');
		} catch {
			// storage blocked: stays as it is
		}
	});
	sync();
}
