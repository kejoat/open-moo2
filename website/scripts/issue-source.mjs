// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads the state of the issues of our own repository from GitHub (#635). Only issues opened by the owner's account
// count, and only number, state, known labels, milestone and days are kept: no title, no text, nothing a stranger wrote.
const REPO = 'kejoat/open-moo2';
const OWNER = 'kejoat';
const LABELS = ['bug', 'enhancement', 'documentation', 'in-progress', 'to-merge', 'needs-owner', 'ready', 'blocked', 'deferred', 'area:re', 'area:tools', 'area:ci', 'area:docs'];
const MILESTONES = ['1.0', 'X.X'];

/** One entry of GitHub's answer in our form, or undefined when it does not count. Throws when the answer has another shape. */
export function convert(x) {
	if (!x || typeof x !== 'object' || !x.user) throw new Error('an issue in the answer has another shape than expected');
	if (x.pull_request || x.user.login !== OWNER) return undefined;
	const day = (d) => (typeof d === 'string' && /^\d{4}-\d{2}-\d{2}T/.test(d) ? d.slice(0, 10) : '');
	const closed = x.state === 'closed';
	if (!Number.isInteger(x.number) || !['open', 'closed'].includes(x.state) || !Array.isArray(x.labels) || !day(x.created_at) || (closed && !day(x.closed_at)))
		throw new Error(`issue ${Number(x.number)}: number, state, labels or dates are not as expected`);
	const names = x.labels.map((l) => (typeof l === 'string' ? l : l.name));
	return {
		n: x.number,
		// "duplicate" counts like "not planned": the work itself has another number
		state: !closed ? 'open' : ['not_planned', 'duplicate'].includes(x.state_reason) ? 'dropped' : 'done',
		labels: LABELS.filter((l) => names.includes(l)),
		milestone: MILESTONES.includes(x.milestone?.title) ? x.milestone.title : '',
		created: day(x.created_at),
		closed: closed ? day(x.closed_at) : '',
	};
}

/** The address of the next page out of the header "link"; only an address of GitHub's interface is accepted. */
export function nextPage(link) {
	const next = /<([^>]+)>;\s*rel="next"/.exec(link ?? '')?.[1];
	if (next && !next.startsWith('https://api.github.com/')) throw new Error('the next page lies outside of api.github.com');
	return next;
}

/** GitHub's entries as our list: only the owner's issues, each once, sorted by number. */
export function toList(entries) {
	if (!Array.isArray(entries)) throw new Error('the answer is not a list');
	const out = new Map();
	for (const i of entries.map(convert)) if (i) out.set(i.n, i);
	if (!out.size) throw new Error('GitHub named no issue at all');
	return [...out.values()].sort((a, b) => a.n - b.n);
}

/** Reads all pages from GitHub's public interface without signing in. Every page is tried three times. */
export async function readIssues({ get = fetch, wait = 3000 } = {}) {
	const headers = { accept: 'application/vnd.github+json', 'user-agent': 'website-build', 'x-github-api-version': '2022-11-28' };
	const all = [];
	let url = `https://api.github.com/repos/${REPO}/issues?state=all&per_page=100&creator=${OWNER}`;
	for (let page = 1; url; page++) {
		if (page > 200) throw new Error('more than 200 pages of issues');
		let answer;
		let list;
		for (let attempt = 1; ; attempt++) {
			try {
				answer = await get(url, { headers, signal: AbortSignal.timeout(20_000) });
				if (!answer.ok) throw new Error(`GitHub answered ${answer.status} for page ${page}`);
				list = await answer.json();
				break;
			} catch (e) {
				if (attempt === 3) throw e;
				await new Promise((r) => setTimeout(r, wait * attempt));
			}
		}
		if (!Array.isArray(list)) throw new Error(`page ${page} is not a list`);
		all.push(...list);
		url = nextPage(answer.headers.get('link'));
	}
	return toList(all);
}

/** The data file as text, one issue per line, so that a new copy gives a short difference. */
export const asText = ({ fetched, live, issues }) =>
	`{\n"fetched": ${JSON.stringify(fetched)},\n"live": ${live},\n"issues": [\n${issues.map((i) => JSON.stringify(i)).join(',\n')}\n]\n}\n`;
