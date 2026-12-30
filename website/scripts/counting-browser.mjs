// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Test of the counting of visits (#1897) and of the side menu (#2509) in a real browser: npm run test:counting -- --out DIR [--browser PATH] [--no-build]
// Builds the site three times into DIR (both services off, both on, GoatCounter alone; made-up identifiers) and opens it in an invisible Chrome or
// Edge. Every request is answered by this program: the site's own from the build, the counting services by small stand-ins.
// Nothing can leave the computer, because the browser gets a rule under which no name resolves. Pictures of the box go to DIR.
// No package needed: the browser is driven through its own debugging port.
// Exit code 0 = all passed, 1 = a fault of the site, 3 = the browser is missing or does not work (nothing is said about the site).
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { extname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const option = (name) => (process.argv.includes(name) ? process.argv[process.argv.indexOf(name) + 1] : undefined);
const OUT = resolve(option('--out') ?? join(ROOT, '../local/tmp/counting-test'));
const IDS = { goatcounter_code: 'made-up', google_measurement_id: 'G-MADEUP0000' };
const HOST = 'kejoat.github.io';
const SITE = `https://${HOST}/open-moo2`;
const SCRIPT = '/open-moo2/vendor/goatcounter-count.v5.js';

/** The browser is missing, does not start or does not answer: no fault of the site. */
class Trouble extends Error {}

/** Builds the site with the given identifiers instead of those of counting.json. */
async function buildSite(name, ids) {
	const { build } = await import('astro');
	const own = { name: 'made-up-identifiers', enforce: 'pre', load: (id) => (/[\\/]src[\\/]data[\\/]counting\.json$/.test(id) ? JSON.stringify(ids) : undefined) };
	await build({ root: ROOT, outDir: join(OUT, name), logLevel: 'error', vite: { plugins: [own] } });
}

/** All HTML files of a build. */
function htmlFiles(dir) {
	return readdirSync(dir, { recursive: true }).map(String).filter((f) => f.endsWith('.html')).map((f) => join(dir, f));
}

/** Nothing in the pages themselves may load from, or connect ahead to, another server. */
function checkPages(name, on) {
	const files = htmlFiles(join(OUT, name));
	assert.ok(files.length > 20, `${name}: only ${files.length} pages`);
	for (const file of files) {
		const html = readFileSync(file, 'utf8');
		for (const [tag] of html.matchAll(/<(?:script|img|iframe|link|source|video|audio)\b[^>]*>/g)) {
			if (/rel="(?:canonical|alternate|sitemap)"/.test(tag)) continue;
			assert.ok(!/(?:src|href|srcset)="(?:https?:)?\/\//.test(tag), `${file}: ${tag}`);
		}
		if (/http-equiv="refresh"/.test(html)) continue;
		assert.equal(html.includes('data-mo-count-box'), on, `${file}: box`);
	}
	console.log(`ok  ${name}: ${files.length} pages load nothing from other servers, box ${on ? 'in every page' : 'in none'}`);
}

/** Starts the browser and connects to it. */
async function startBrowser() {
	const named = option('--browser');
	const found = (named ? [named] : [
		'C:/Program Files/Google/Chrome/Application/chrome.exe', 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
		'/usr/bin/google-chrome', '/usr/bin/chromium', '/usr/bin/chromium-browser',
	]).find((p) => existsSync(p));
	if (!found) throw new Trouble('no Chrome or Edge found on this computer: name one with --browser PATH');
	console.log(`browser: ${found}`);
	const profile = join(OUT, 'profile');
	rmSync(profile, { recursive: true, force: true });
	const child = spawn(found, [
		'--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`, '--no-first-run', '--disable-background-networking',
		'--disable-component-update', '--disable-sync', '--mute-audio', '--host-resolver-rules=MAP * ~NOTFOUND', '--no-proxy-server', 'about:blank',
	], { stdio: 'ignore', windowsHide: true });
	let broken = '';
	child.once('error', (e) => { broken = e.message; });
	process.once('exit', () => child.kill()); // also when this program gives up
	const portFile = join(profile, 'DevToolsActivePort');
	for (let i = 0; i < 300 && !broken && child.exitCode === null && !(existsSync(portFile) && readFileSync(portFile, 'utf8').includes('/')); i++) await sleep(100);
	if (!existsSync(portFile)) throw new Trouble(`the browser did not start within 30 seconds (${broken || `exit code ${child.exitCode}`})`);
	const [port, path] = readFileSync(portFile, 'utf8').trim().split('\n');
	const socket = new WebSocket(`ws://127.0.0.1:${port}${path}`);
	await new Promise((ok, bad) => { socket.onopen = ok; socket.onerror = () => bad(new Trouble('no connection to the browser')); });
	const waiting = new Map();
	socket.onclose = () => { for (const w of waiting.values()) w.bad(new Trouble('the browser has ended')); };
	const listeners = [];
	let last = 0;
	socket.onmessage = ({ data }) => {
		const m = JSON.parse(data);
		if (m.id) {
			const w = waiting.get(m.id);
			waiting.delete(m.id);
			if (m.error) w.bad(new Error(`${w.method}: ${m.error.message}`));
			else w.ok(m.result);
		} else for (const l of listeners) l(m);
	};
	const send = (method, params = {}, sessionId = undefined) => new Promise((ok, bad) => {
		const id = ++last;
		const timer = setTimeout(() => { waiting.delete(id); bad(new Trouble(`${method}: no answer within 30 seconds`)); }, 30000);
		waiting.set(id, { ok: (r) => { clearTimeout(timer); ok(r); }, bad: (e) => { clearTimeout(timer); bad(e); }, method });
		socket.send(JSON.stringify({ id, method, params, sessionId }));
	});
	const stop = async () => {
		const ended = new Promise((ok) => child.once('exit', ok));
		await Promise.race([send('Browser.close').catch(() => {}), sleep(3000)]);
		await Promise.race([ended, sleep(5000)]);
		if (child.exitCode === null) child.kill();
	};
	return { send, listeners, stop };
}

const sleep = (ms) => new Promise((ok) => setTimeout(ok, ms));
const TYPES = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml', '.json': 'application/json', '.woff2': 'font/woff2', '.webp': 'image/webp' };
// Stand-in for Google's script: sets the two cookies as the settings say, as the real one does.
const FAKE_GTAG = `(() => { const c = dataLayer.map((a) => [...a]).find((a) => a[0] === 'config'); const o = c[2];
	for (const n of ['_ga', '_ga_' + c[1].slice(2)]) document.cookie = n + '=1;path=' + o.cookie_path + ';domain=' + o.cookie_domain + ';max-age=' + o.cookie_expires + ';' + o.cookie_flags; })()`;

/** A tab with its own empty storage. `before` runs in every page first; `asked` collects the requests that matter. */
async function newTab(browser, { before = '', javascript = true, dir = 'on' } = {}) {
	const { browserContextId } = await browser.send('Target.createBrowserContext');
	const open = async () => {
		const { targetId } = await browser.send('Target.createTarget', { url: 'about:blank', browserContextId });
		const { sessionId } = await browser.send('Target.attachToTarget', { targetId, flatten: true });
		const send = (method, params) => browser.send(method, params, sessionId);
		const asked = [];
		let loads = 0;
		browser.listeners.push((m) => {
			if (m.sessionId !== sessionId) return;
			if (m.method === 'Page.loadEventFired') loads++;
			if (m.method !== 'Fetch.requestPaused') return;
			const url = new URL(m.params.request.url);
			const reply = (code, type = '', body = '') => send('Fetch.fulfillRequest', {
				requestId: m.params.requestId, responseCode: code, body: Buffer.from(body).toString('base64'),
				responseHeaders: [...(type ? [{ name: 'content-type', value: type }] : []), { name: 'access-control-allow-origin', value: '*' }],
			}).catch(() => {}); // the page may be gone already
			if (url.pathname === SCRIPT || !url.pathname.startsWith('/open-moo2/')) asked.push(url);
			if (url.pathname.startsWith('/open-moo2/')) {
				let file = join(OUT, dir, decodeURIComponent(url.pathname.slice('/open-moo2/'.length)));
				if (url.pathname.endsWith('/')) file = join(file, 'index.html');
				if (existsSync(file)) reply(200, TYPES[extname(file)] ?? 'application/octet-stream', readFileSync(file));
				else reply(404);
			} else if (url.hostname === 'www.googletagmanager.com') reply(200, 'text/javascript', FAKE_GTAG);
			else reply(204);
		});
		await send('Page.enable');
		await send('Fetch.enable', { patterns: [{ urlPattern: '*' }] });
		if (before) await send('Page.addScriptToEvaluateOnNewDocument', { source: before });
		if (!javascript) await send('Emulation.setScriptExecutionDisabled', { value: true });
		const run = async (expression) => {
			const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
			if (r.exceptionDetails) throw new Error(`${expression}: ${r.exceptionDetails.exception?.description ?? r.exceptionDetails.text}`);
			return r.result.value;
		};
		const loaded = async (count, Kind) => {
			for (let i = 0; i < 200 && loads < count; i++) await sleep(100);
			if (loads < count) throw new Kind('the page did not load within 20 seconds');
			await sleep(400);
		};
		return {
			asked, send, run,
			names: () => asked.map((u) => u.hostname + u.pathname).sort(),
			reloaded: (n) => loaded(n, Error), count: () => loads,
			go: async (path, base = SITE) => { const n = loads; await send('Page.navigate', { url: base + path }); await loaded(n + 1, Trouble); },
			box: () => run("(() => { const b = document.querySelector('[data-mo-count-box]'); return !!b && b.getClientRects().length > 0; })()"),
			answer: () => run("localStorage.getItem('openmoo2-counting')"),
			click: (sel) => run(`document.querySelector(${JSON.stringify(sel)}).click()`),
			foot: () => run("document.querySelector('.mo-foot-count').innerText.replace(/\\s+/g, ' ').trim()"),
			cookies: async () => (await browser.send('Storage.getCookies', { browserContextId })).cookies,
			press: async (key, code, more = {}) => {
				for (const type of ['keyDown', 'keyUp']) await send('Input.dispatchKeyEvent', { type, key, code: key, windowsVirtualKeyCode: code, ...(type === 'keyDown' ? more : {}) });
				await sleep(150);
			},
			size: (width, height) => send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: width < 600 }),
			picture: async (file) => writeFileSync(join(OUT, file), Buffer.from((await send('Page.captureScreenshot', { format: 'png' })).data, 'base64')),
		};
	};
	return { ...(await open()), another: open };
}

/** How the side menu stands: seen, lying over the page, what the button says, page behind it out of reach. */
const menuOf = (t) => t.run(`(() => { const m = document.getElementById('starlight__sidebar'); return { shown: m.getClientRects().length > 0, over: m.matches(':popover-open'),
	expanded: document.querySelector('.mo-menu-button').getAttribute('aria-expanded'), inert: document.querySelector('.main-frame').inert }; })()`);
const mouse = async (t, x, y) => {
	for (const type of ['mousePressed', 'mouseReleased']) await t.send('Input.dispatchMouseEvent', { type, x, y, button: 'left', clickCount: 1 });
};
const COUNTED = ['kejoat.github.io' + SCRIPT, 'made-up.goatcounter.com/count', 'www.googletagmanager.com/gtag/js'];
const tests = {
	async 'first visit: the box, and no request, cookie or stored answer before it is answered'(b) {
		for (const path of ['/', '/de/', '/about/legal/', '/de/about/legal/']) {
			const t = await newTab(b);
			await t.go(path);
			assert.equal(await t.box(), true, path);
			assert.deepEqual(t.names(), []);
			assert.deepEqual(await t.cookies(), []);
			assert.equal(await t.answer(), null);
		}
	},
	async 'Do Not Track and Global Privacy Control: no box, no counting, also with an older yes'(b) {
		for (const signal of ["doNotTrack', { get: () => '1' }", "globalPrivacyControl', { get: () => true }"]) {
			for (const old of ['', "if (location.protocol === 'https:') localStorage.setItem('openmoo2-counting', 'yes goatcounter google');"]) {
				const t = await newTab(b, { before: `Object.defineProperty(navigator, '${signal}); ${old}` });
				await t.go('/');
				assert.equal(await t.box(), false);
				assert.deepEqual(t.names(), []);
				assert.equal(await t.foot(), 'Your visit is not counted, because your browser asks for that.');
			}
		}
	},
	async 'no: nothing is loaded, now and on the next page'(b) {
		const t = await newTab(b);
		await t.go('/');
		await t.click('[data-mo-count=no]');
		assert.equal(await t.box(), false);
		await t.go('/de/');
		assert.equal(await t.box(), false);
		assert.equal(await t.answer(), 'no');
		assert.equal(await t.foot(), 'Dein Besuch wird nicht gezählt. Antwort ändern');
		assert.deepEqual(t.names(), []);
		assert.deepEqual(await t.cookies(), []);
	},
	async 'yes: both services, everything of advertising denied; then a no stops both and removes the cookies'(b) {
		const t = await newTab(b, { before: "if (location.protocol === 'https:') document.cookie = '_ga=other;path=/';" });
		await t.go('/');
		await t.click('[data-mo-count=yes]');
		await sleep(600);
		assert.equal(await t.box(), false);
		assert.deepEqual(t.names(), COUNTED);
		assert.equal(t.asked.find((u) => u.hostname === 'made-up.goatcounter.com').searchParams.get('p'), '/open-moo2/');
		assert.equal(t.asked.find((u) => u.hostname === 'www.googletagmanager.com').search, '?id=G-MADEUP0000');
		const queue = await t.run('dataLayer.map((a) => [...a].map((x) => (x instanceof Date ? 0 : x)))');
		assert.deepEqual(queue[0], ['consent', 'default', { ad_storage: 'denied', ad_user_data: 'denied', ad_personalization: 'denied', analytics_storage: 'denied' }]);
		assert.deepEqual(queue[1], ['consent', 'update', { analytics_storage: 'granted' }]);
		assert.deepEqual(queue.slice(2).map((a) => a[0]), ['set', 'js', 'config']);
		assert.equal(queue[4][2].allow_google_signals, false);
		assert.equal(queue[4][2].allow_ad_personalization_signals, false);
		// an outgoing link is told without the text after "?", an internal one not at all
		await t.run("(() => { for (const href of ['https://example.org/a?secret=1', '/open-moo2/de/']) { const a = document.createElement('a'); a.href = href; a.onclick = (e) => e.preventDefault(); document.body.append(a); a.click(); } })()");
		assert.deepEqual(await t.run('dataLayer.slice(5).map((a) => [...a])'), [['event', 'outgoing_link', { link_url: 'https://example.org/a', link_domain: 'example.org' }]]);
		// the next page counts without asking again
		t.asked.length = 0;
		await t.go('/de/');
		assert.equal(await t.box(), false);
		assert.deepEqual(t.names(), COUNTED);
		assert.equal(await t.foot(), 'Dein Besuch wird gezählt. Antwort ändern');
		const ours = (await t.cookies()).filter((c) => c.path === '/open-moo2/');
		assert.deepEqual(ours.map((c) => c.name).sort(), ['_ga', '_ga_MADEUP0000']);
		// a second tab has the services too; the no of the first one stops it as well
		const second = await t.another();
		await second.go('/');
		assert.deepEqual(second.names(), COUNTED);
		t.asked.length = second.asked.length = 0;
		const before = [t.count(), second.count()];
		await t.click('.mo-foot-count [data-mo-count=open]');
		assert.equal(await t.box(), true);
		await t.click('[data-mo-count=no]');
		await t.reloaded(before[0] + 1);
		await second.reloaded(before[1] + 1);
		for (const tab of [t, second]) {
			assert.equal(await tab.run('typeof dataLayer + typeof goatcounter'), 'undefinedundefined');
			await tab.go('/about/legal/');
			assert.deepEqual(tab.names(), []);
		}
		// a cookie of another site under the same host name is not ours to remove
		assert.deepEqual((await t.cookies()).map((c) => c.name + c.path), ['_ga/']);
	},
	async 'a yes to one service does not hold for a second one'(b) {
		const t = await newTab(b, { before: "if (location.protocol === 'https:') localStorage.setItem('openmoo2-counting', 'yes goatcounter');" });
		await t.go('/');
		assert.equal(await t.box(), true);
		assert.deepEqual(t.names(), []);
	},
	async 'a service switched off later: its cookies go, those of another site stay'(b) {
		const old = "if (location.protocol === 'https:' && !sessionStorage.getItem('x')) { sessionStorage.setItem('x', 1); localStorage.setItem('openmoo2-counting', 'yes goatcounter google'); document.cookie = '_ga=other;path=/'; for (const n of ['_ga', '_ga_MADEUP0000']) document.cookie = n + '=1;path=/open-moo2/;domain=kejoat.github.io;max-age=9999;secure'; }";
		for (const [dir, asked] of [['off', []], ['goat', COUNTED.slice(0, 2)]]) {
			const t = await newTab(b, { before: old, dir });
			await t.go('/de/');
			assert.deepEqual((await t.cookies()).map((c) => c.name + c.path), ['_ga/'], dir);
			assert.deepEqual(t.names(), asked, dir);
		}
	},
	async 'no room in the storage: the box closes, a yes is not counted, a no ends an older yes'(b) {
		const full = "Storage.prototype.setItem = function (k) { if (k === 'openmoo2-counting') throw new DOMException('full', 'QuotaExceededError'); };";
		const t = await newTab(b, { before: full });
		await t.go('/');
		await t.click('[data-mo-count=yes]');
		assert.equal(await t.box(), false);
		assert.deepEqual(t.names(), []);
		const u = await newTab(b, { before: "if (location.protocol === 'https:' && !sessionStorage.getItem('x')) { sessionStorage.setItem('x', 1); localStorage.setItem('openmoo2-counting', 'yes goatcounter google'); } " + full });
		await u.go('/');
		assert.deepEqual(u.names(), COUNTED);
		u.asked.length = 0;
		const before = u.count();
		await u.click('[data-mo-count=no]');
		await u.reloaded(before + 1);
		assert.deepEqual(u.names(), []);
		assert.equal(await u.answer(), null);
	},
	async 'phone: the box is gone while the menu is open'(b) {
		const t = await newTab(b);
		await t.size(390, 800);
		await t.go('/about/legal/');
		assert.equal(await t.box(), true);
		await t.click('.mo-menu-button');
		assert.deepEqual(await menuOf(t), { shown: true, over: true, expanded: 'true', inert: true });
		assert.equal(await t.box(), false);
		await t.click('.mo-menu-button');
		assert.deepEqual(await menuOf(t), { shown: false, over: false, expanded: 'false', inert: false });
		assert.equal(await t.box(), true);
	},
	async 'menu beside the text: open at first, the button folds it, kept for the next page'(b) {
		const t = await newTab(b);
		await t.size(1366, 650);
		await t.go('/about/legal/');
		const textLeft = () => t.run("document.querySelector('.main-pane').getBoundingClientRect().left");
		assert.deepEqual(await menuOf(t), { shown: true, over: false, expanded: 'true', inert: false });
		assert.ok(await textLeft() > 200);
		await t.click('.mo-menu-button');
		assert.deepEqual(await menuOf(t), { shown: false, over: false, expanded: 'false', inert: false });
		assert.equal(await textLeft(), 0);
		await t.go('/de/remake/last-24-hours/');
		assert.equal((await menuOf(t)).shown, false);
		assert.equal(await t.run("document.querySelector('.mo-menu-button').getAttribute('aria-label')"), 'Menü');
		await t.run("document.querySelector('.mo-menu-button').focus()");
		await t.press('Enter', 13, { text: '\r' });
		assert.equal((await menuOf(t)).shown, true);
		assert.equal(await t.run("localStorage.getItem('openmoo2-menu')"), null);
		// folded in the middle of a page: the text that is read stays where it is, there and back
		await t.size(900, 650);
		await t.go('/about/legal/');
		await t.run("scrollBy({ top: document.querySelector('#privacy').getBoundingClientRect().top - 70, behavior: 'instant' })");
		const heading = () => t.run("document.querySelector('#privacy').getBoundingClientRect().top");
		for (let i = 0; i < 2; i++) {
			await t.click('.mo-menu-button');
			assert.ok(Math.abs((await heading()) - 70) < 3, `the text moved to ${await heading()}`);
		}
		// Escape from inside the menu: closed, the focus goes to the button
		await t.run("document.querySelector('.mo-nav a').focus()");
		await t.press('Escape', 27);
		assert.equal((await menuOf(t)).shown, false);
		assert.equal(await t.run("document.activeElement.matches('.mo-menu-button')"), true);
	},
	async 'very narrow phones: the whole top bar is inside the window'(b) {
		for (const path of ['/', '/de/', '/about/legal/']) for (const width of [320, 340, 368, 369]) {
			const t = await newTab(b);
			await t.size(width, 640);
			await t.go(path);
			const right = await t.run("Math.max(...[...document.querySelectorAll('.mo-top > *')].map((e) => e.getBoundingClientRect().right))");
			assert.ok(right <= width, `${path} ${width}: the bar ends at ${right}`);
		}
	},
	async 'menu of the home page: closed at every visit, lies over the page, closes with Escape, a click beside it and a link'(b) {
		for (const path of ['/', '/de/']) {
			const t = await newTab(b, { before: "if (location.protocol === 'https:') localStorage.setItem('openmoo2-counting', 'no');" });
			await t.size(1366, 650);
			await t.go(path);
			const closed = { shown: false, over: false, expanded: 'false', inert: false };
			const open = { shown: true, over: true, expanded: 'true', inert: true };
			const map = () => t.run("JSON.stringify(document.querySelector('.mo-map').getBoundingClientRect())");
			const before = await map();
			assert.deepEqual(await menuOf(t), closed);
			// second stop of the Tab key, after the skip link; the closed menu is no stop
			for (let i = 0; i < 2; i++) await t.press('Tab', 9);
			assert.equal(await t.run("document.activeElement.matches('.mo-menu-button')"), true);
			await t.press('Tab', 9);
			assert.equal(await t.run("document.activeElement.matches('.mo-brand')"), true);
			await t.run("document.querySelector('.mo-menu-button').focus()");
			await t.press('Enter', 13, { text: '\r' });
			assert.deepEqual(await menuOf(t), open);
			assert.equal(await map(), before, 'the map moved');
			await t.press('Tab', 9);
			assert.equal(await t.run("document.activeElement.closest('#starlight__sidebar') !== null"), true);
			await t.press('Escape', 27);
			assert.deepEqual(await menuOf(t), closed);
			assert.equal(await t.run("document.activeElement.matches('.mo-menu-button')"), true);
			await t.click('.mo-menu-button');
			await mouse(t, 900, 400);
			await sleep(200);
			assert.deepEqual(await menuOf(t), closed);
			await t.click('.mo-menu-button');
			const loads = t.count();
			const [x, y] = await t.run("(() => { const r = document.querySelector('.mo-nav-home a').getBoundingClientRect(); return [r.left + 20, r.top + r.height / 2]; })()");
			await mouse(t, x, y); // a real click: one by script would also reach a link that nobody can click
			await t.reloaded(loads + 1);
			assert.deepEqual(await menuOf(t), closed);
			assert.equal(await t.run("localStorage.getItem('openmoo2-menu')"), null);
		}
	},
	async 'print: no box, no button, no empty strip'(b) {
		const t = await newTab(b);
		await t.go('/about/legal/');
		assert.notEqual(await t.run('getComputedStyle(document.body).paddingBottom'), '0px');
		await t.send('Emulation.setEmulatedMedia', { media: 'print' });
		assert.equal(await t.run('getComputedStyle(document.body).paddingBottom'), '0px');
		assert.equal(await t.box(), false);
		assert.equal(await t.run("getComputedStyle(document.querySelector('.mo-menu-button')).display"), 'none');
		assert.equal(await t.run("[...document.querySelectorAll('.mo-count-open')].some((e) => e.getClientRects().length > 0)"), false);
	},
	async 'low windows and large zoom: every part of the box can be reached'(b) {
		for (const path of ['/', '/de/']) for (const [width, height] of [[320, 180], [320, 256], [640, 360], [320, 400]]) {
			const t = await newTab(b);
			await t.size(width, height);
			await t.go(path);
			if (height === 180) await t.picture(`low-${path === '/' ? 'en' : 'de'}.png`);
			for (const part of ['.mo-ask-title', '.mo-ask a', '[data-mo-count=yes]', '[data-mo-count=no]']) {
				const seen = await t.run(`(() => { const e = document.querySelector('${part}'); e.scrollIntoView({ block: 'center', behavior: 'instant' }); const r = e.getClientRects()[0];
					return e.contains(document.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2)); })()`);
				assert.ok(seen, `${path} ${width}x${height}: ${part} cannot be reached`);
			}
		}
	},
	async 'keyboard: box right after the skip link, Enter answers, Escape keeps the answer, the focus goes back'(b) {
		const t = await newTab(b);
		await t.go('/');
		const at = () => t.run("(document.activeElement.dataset.moCount ?? document.activeElement.getAttribute('href') ?? document.activeElement.className)");
		const seen = [];
		for (let i = 0; i < 4; i++) { await t.press('Tab', 9); seen.push(await at()); }
		assert.deepEqual(seen, ['#_top', '/open-moo2/about/legal/#privacy', 'yes', 'no']);
		await t.press('Enter', 13, { text: '\r' });
		assert.equal(await t.answer(), 'no');
		await t.run("document.querySelector('.mo-foot-count [data-mo-count=open]').focus()");
		await t.press('Enter', 13, { text: '\r' });
		assert.equal(await t.box(), true);
		assert.equal(await at(), 'mo-ask');
		await t.press('Escape', 27);
		assert.equal(await t.box(), false);
		assert.equal(await at(), 'open');
		assert.equal(await t.answer(), 'no');
		assert.deepEqual(t.names(), []);
	},
	async 'screen readers: a region with name and text, two buttons'(b) {
		const t = await newTab(b);
		await t.go('/de/');
		const { nodes } = await t.send('Accessibility.getFullAXTree');
		const box = nodes.find((n) => n.role?.value === 'region' && n.name?.value === 'Dürfen wir deinen Besuch zählen?');
		assert.ok(box, 'region not found');
		assert.match(box.description.value, /GoatCounter und Google Analytics/);
		for (const name of ['Ja, gern', 'Nein, danke']) assert.ok(nodes.some((n) => n.role?.value === 'button' && n.name?.value === name), name);
	},
	async 'without JavaScript, and under another address: nothing'(b) {
		const plain = await newTab(b, { javascript: false });
		await plain.go('/');
		const { root } = await plain.send('DOM.getDocument');
		const { nodeId } = await plain.send('DOM.querySelector', { nodeId: root.nodeId, selector: '[data-mo-count-box]' });
		await assert.rejects(plain.send('DOM.getBoxModel', { nodeId }), /box model/);
		assert.deepEqual(plain.names(), []);
		const copy = await newTab(b, { before: "if (location.protocol === 'https:') localStorage.setItem('openmoo2-counting', 'yes goatcounter google');" });
		await copy.go('/', 'https://copy.example/open-moo2');
		assert.equal(await copy.box(), false);
		assert.deepEqual(copy.names(), []);
	},
	async 'both services off: no box, no foot line, nothing asked'(b) {
		const t = await newTab(b, { dir: 'off' });
		await t.go('/about/legal/');
		assert.equal(await t.box(), false);
		assert.equal(await t.run("document.querySelectorAll('.mo-foot-count, [data-mo-count]').length"), 0);
		assert.match(await t.run('document.body.innerText'), /has no analytics or tracking/);
		assert.deepEqual(t.names(), []);
	},
	async 'looks: yes and no are equal, the box fits, pictures'(b) {
		for (const lang of ['en', 'de']) for (const [width, height] of [[320, 640], [390, 800], [1440, 900]]) for (const theme of ['dark', 'light']) {
			const t = await newTab(b, { before: `if (location.protocol === 'https:') localStorage.setItem('starlight-theme', '${theme}');` });
			await t.size(width, height);
			await t.go(lang === 'de' ? '/de/' : '/');
			const m = await t.run(`(() => { const r = (s) => document.querySelector(s).getBoundingClientRect(); const [a, y, n] = ['.mo-ask', '[data-mo-count=yes]', '[data-mo-count=no]'].map(r);
				const look = (s) => { const c = getComputedStyle(document.querySelector(s)); return [c.color, c.backgroundColor, c.borderColor, c.fontSize, c.fontWeight].join(); };
				return { same: look('[data-mo-count=yes]') === look('[data-mo-count=no]'), y: [y.width, y.height], n: [n.width, n.height], left: a.left, right: a.right, top: a.top, wide: document.documentElement.scrollWidth, height: a.height }; })()`);
			assert.ok(m.same, 'the buttons look different');
			assert.deepEqual(m.y.map(Math.round), m.n.map(Math.round));
			assert.ok(m.left >= 0 && m.right <= width && m.top >= 0 && m.height < height / 2, JSON.stringify(m));
			assert.ok(m.wide <= width, `the page is ${m.wide} wide in a window of ${width}`);
			await t.picture(`box-${lang}-${width}-${theme}.png`);
			await t.run('scrollTo({ top: document.body.scrollHeight, behavior: "instant" })');
			await sleep(200);
			assert.ok(await t.run("document.querySelector('.mo-foot-count').getBoundingClientRect().bottom <= document.querySelector('.mo-ask').getBoundingClientRect().top"), 'the box covers the foot of the page');
			await t.picture(`foot-${lang}-${width}-${theme}.png`);
		}
		for (const [lang, path] of [['en', '/about/legal/#privacy'], ['de', '/de/about/legal/#datenschutz']]) {
			const t = await newTab(b, { before: "if (location.protocol === 'https:') localStorage.setItem('openmoo2-counting', 'no');" });
			await t.size(1280, 1100);
			await t.go(path);
			await t.picture(`privacy-${lang}.png`);
		}
	},
};

mkdirSync(OUT, { recursive: true });
if (!process.argv.includes('--no-build')) {
	await buildSite('off', { goatcounter_code: '', google_measurement_id: '' });
	await buildSite('on', IDS);
	await buildSite('goat', { ...IDS, google_measurement_id: '' });
}
checkPages('off', false);
checkPages('goat', true);
checkPages('on', true);
/** Ends with exit code 3: the browser is the trouble, not the site. */
function giveUp(error) {
	console.error(`NOT CHECKED, no fault of the site: ${error.message}`);
	process.exit(failed ? 1 : 3);
}
let failed = 0;
setTimeout(() => giveUp(new Trouble('the browser took more than 5 minutes')), 300000).unref();
const browser = await startBrowser().catch((error) => giveUp(error));
try {
	for (const [name, run] of Object.entries(tests)) {
		try {
			await run(browser);
			console.log(`ok  ${name}`);
		} catch (error) {
			if (error instanceof Trouble) giveUp(error);
			failed++;
			console.error(`FAILED  ${name}\n${error.stack}`);
		}
	}
} finally {
	await browser.stop();
}
console.log(failed ? `${failed} of ${Object.keys(tests).length} failed` : `all ${Object.keys(tests).length} passed; pictures in ${OUT}`);
process.exit(failed ? 1 : 0);
