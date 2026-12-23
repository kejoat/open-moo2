// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Shows the pictures of the decisions pages as large as the window, over the page. Used by the public page and, read by
// decisions_local.py, by the local one. A click zooms to that spot and back, the arrow keys change the picture, Escape closes.
(() => {
	const links = [...document.querySelectorAll('a[data-view]')];
	if (!links.length) return;
	const make = (tag, name, parent) => {
		const e = document.createElement(tag);
		e.className = name;
		parent.append(e);
		return e;
	};
	const dialog = make('dialog', 'pv', document.body);
	const stage = make('div', 'pv-stage', dialog);
	const img = make('img', 'pv-img', stage);
	const bar = make('div', 'pv-bar', dialog);
	const text = make('span', 'pv-text', bar);
	const buttons = ['\u2039', '\u203a', '\u00d7'].map((sign) => {
		const b = make('button', 'pv-button', bar);
		b.type = 'button';
		b.textContent = sign;
		return b;
	});
	['Previous picture', 'Next picture', 'Close'].forEach((name, i) => buttons[i].setAttribute('aria-label', name));
	const ZOOM = 2.5;
	let at = 0;
	let zoomed = false;

	// The largest size with the picture's own proportions, or that times ZOOM; large pixels stay sharp.
	const layout = () => {
		const w = Number(img.dataset.w);
		const h = Number(img.dataset.h);
		const scale = Math.min(stage.clientWidth / w, stage.clientHeight / h) * (zoomed ? ZOOM : 1);
		img.style.width = `${Math.floor(w * scale)}px`;
		img.style.height = `${Math.floor(h * scale)}px`;
		img.style.imageRendering = scale * devicePixelRatio >= 2 ? 'pixelated' : 'auto';
		dialog.classList.toggle('pv-zoomed', zoomed);
	};
	const show = (index) => {
		at = (index + links.length) % links.length;
		const small = links[at].querySelector('img');
		zoomed = false;
		img.src = links[at].href;
		img.alt = small.alt;
		img.dataset.w = small.getAttribute('width');
		img.dataset.h = small.getAttribute('height');
		text.textContent = links[at].dataset.view;
		layout();
	};
	links.forEach((link, i) =>
		link.addEventListener('click', (e) => {
			if (e.ctrlKey || e.shiftKey || e.metaKey) return; // the browser's own "new tab"
			e.preventDefault();
			dialog.showModal();
			show(i);
		}),
	);
	// Zoom: the clicked spot of the picture moves to the middle of the window.
	img.addEventListener('click', (e) => {
		const box = img.getBoundingClientRect();
		const x = (e.clientX - box.left) / box.width;
		const y = (e.clientY - box.top) / box.height;
		zoomed = !zoomed;
		layout();
		stage.scrollTo(img.offsetWidth * x - stage.clientWidth / 2, img.offsetHeight * y - stage.clientHeight / 2);
	});
	stage.addEventListener('click', (e) => {
		if (e.target === stage) dialog.close();
	});
	buttons[0].addEventListener('click', () => show(at - 1));
	buttons[1].addEventListener('click', () => show(at + 1));
	buttons[2].addEventListener('click', () => dialog.close());
	dialog.addEventListener('keydown', (e) => {
		if (e.key !== 'ArrowLeft' && e.key !== 'ArrowRight') return;
		e.preventDefault();
		show(at + (e.key === 'ArrowRight' ? 1 : -1));
	});
	dialog.addEventListener('close', () => links[at].focus({ preventScroll: true }));
	addEventListener('resize', () => dialog.open && layout());
})();
