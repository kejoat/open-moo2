// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Counting of visits in the browser (#1897): shows the box, keeps the answer, and loads the two services only after a yes.
// The identifiers and addresses come from the attributes of the box (CountingBox.astro).
import { ANSWER_KEY, answerText, browserSaysNo, stateOf, type Counting, type State } from '../lib/counting';

type Win = { dataLayer?: unknown[]; doNotTrack?: unknown } & Record<string, unknown>;
const win = window as unknown as Win;

/** Can this browser keep an answer? Without that nothing is asked and nothing is counted. */
function storageWorks(): boolean {
	try {
		localStorage.setItem(`${ANSWER_KEY}-test`, '1');
		localStorage.removeItem(`${ANSWER_KEY}-test`);
		return true;
	} catch {
		return false;
	}
}

function run(box: HTMLElement): void {
	const { goatcounter = '', google = '', host, script = '', hash = '', path = '/' } = box.dataset;
	// Only the published site counts: not a preview on one's own computer and not a copy under another address.
	if (location.hostname !== host || !storageWorks()) return;
	const ids: Counting = { goatcounter, google };
	let loaded = false; // the services were loaded on this page
	let opener: HTMLElement | null = null; // the button that opened the box again

	const state = (): State =>
		stateOf(localStorage.getItem(ANSWER_KEY), browserSaysNo(navigator as { globalPrivacyControl?: unknown }, win), ids);
	/** Google's queue; it takes the `arguments` object only, not an ordinary list. */
	const gtag: (...args: unknown[]) => void = function () {
		(win.dataLayer ??= []).push(arguments);
	};

	/** Adds a script to the page. */
	const load = (src: string, more: (s: HTMLScriptElement) => void = () => {}): void => {
		const s = document.createElement('script');
		s.async = true;
		more(s);
		s.src = src;
		document.head.append(s);
	};

	/** After a yes: both services, once per page. */
	const start = (): void => {
		if (loaded) return;
		loaded = true;
		if (goatcounter) {
			load(script, (s) => {
				s.integrity = hash;
				s.dataset.goatcounter = `https://${goatcounter}.goatcounter.com/count`;
			});
		}
		if (google) {
			// consent mode: everything denied first, then only the statistics; nothing for advertising, ever
			gtag('consent', 'default', { ad_storage: 'denied', ad_user_data: 'denied', ad_personalization: 'denied', analytics_storage: 'denied' });
			gtag('consent', 'update', { analytics_storage: 'granted' });
			gtag('set', 'ads_data_redaction', true);
			gtag('js', new Date());
			gtag('config', google, {
				allow_google_signals: false,
				allow_ad_personalization_signals: false,
				cookie_domain: location.hostname,
				cookie_path: path, // the cookies belong to this site only, not to others under the same host name
				cookie_expires: 365 * 24 * 60 * 60,
				cookie_flags: 'SameSite=Lax;Secure',
			});
			load(`https://www.googletagmanager.com/gtag/js?id=${google}`);
		}
	};

	/** Removes the cookies of Google Analytics that this site has set. */
	const removeCookies = (): void => {
		for (const part of document.cookie.split(';')) {
			const name = part.split('=')[0].trim();
			if (name !== '_ga' && !name.startsWith('_ga_')) continue;
			for (const domain of ['', `;domain=${location.hostname}`]) document.cookie = `${name}=;path=${path}${domain};max-age=0;secure`;
		}
	};

	/** Without a yes: stops both, removes the cookies, and loads the page new so that no part of the services stays in it. */
	const stop = (): void => {
		if (loaded && google) win[`ga-disable-${google}`] = true;
		removeCookies();
		if (loaded) location.reload();
	};

	/** Shows or hides the box; while it is open the page can be scrolled past it. */
	const show = (open: boolean): void => {
		box.hidden = !open;
		document.documentElement.style.setProperty('--mo-ask-h', open ? `${box.offsetHeight + 24}px` : '0px');
		if (!open && opener) {
			opener.focus();
			opener = null;
		}
	};

	/** Brings box, foot line and services in line with what holds now. */
	const sync = (): void => {
		const now = state();
		for (const e of document.querySelectorAll<HTMLElement>('[data-mo-count-for]')) {
			e.hidden = !e.dataset.moCountFor!.split(' ').includes(now);
		}
		show(now === 'unasked');
		if (now === 'yes') start();
		else stop();
	};

	document.addEventListener('click', (e) => {
		const button = (e.target as Element).closest<HTMLElement>('[data-mo-count]');
		if (!button) return;
		if (button.dataset.moCount === 'open') {
			opener = button;
			show(true);
			box.focus();
			return;
		}
		localStorage.setItem(ANSWER_KEY, answerText(button.dataset.moCount === 'yes', ids));
		sync();
	});
	// Escape closes the box without an answer: an answer given before stays, without one nothing is counted.
	box.addEventListener('keydown', ({ key }) => {
		if (key === 'Escape') show(false);
	});
	// Outgoing links for Google Analytics; a name of our own, because "click" is reserved there. No text after "?".
	const outgoing = (e: MouseEvent): void => {
		const a = (e.target as Element).closest<HTMLAnchorElement>('a[href]');
		if (!loaded || !google || e.button > 1 || !a || !/^https?:$/.test(a.protocol) || a.hostname === location.hostname) return;
		gtag('event', 'outgoing_link', { link_url: a.origin + a.pathname, link_domain: a.hostname });
	};
	document.addEventListener('click', outgoing);
	document.addEventListener('auxclick', outgoing);
	addEventListener('resize', () => box.hidden || show(true));
	// The answer was changed in another tab, or this page comes back from the browser's memory.
	addEventListener('storage', ({ key }) => {
		if (key === ANSWER_KEY || key === null) sync();
	});
	addEventListener('pageshow', (e) => {
		if (e.persisted) sync();
	});
	sync();
}

const box = document.querySelector<HTMLElement>('[data-mo-count-box]');
if (box) run(box);
