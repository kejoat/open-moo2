// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Checks that every English page has a German counterpart and vice versa (website-plan.md section 4: same structure in both
// languages). English pages live in src/content/docs/, German ones in src/content/docs/de/. In German texts it is "der Mod", as in the
// game: "eine Mod" is a fault (#2522; the pages, the tables of src/data and the German guides of docs/modding).
import { readdirSync, readFileSync, statSync } from 'node:fs';
import { join, relative, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const DOCS = fileURLToPath(new URL('../src/content/docs/', import.meta.url));
const PAGE = /\.(md|mdx)$/;

/** All page paths below dir, relative to it, without extension, skipping the given subfolders. */
function pages(dir, skip = []) {
	const out = [];
	const walk = (d) => {
		for (const name of readdirSync(d)) {
			const full = join(d, name);
			if (statSync(full).isDirectory()) {
				if (!skip.includes(relative(dir, full))) walk(full);
			} else if (PAGE.test(name)) {
				out.push(relative(dir, full).split(sep).join('/').replace(PAGE, ''));
			}
		}
	};
	walk(dir);
	return new Set(out);
}

/** Places of a German text where "Mod" is feminine, each with its line: "12: einer Mod". */
export function feminineMods(text) {
	const wrong = /(?<!\p{L})(?:die|eine|einer|keine|keiner|diese|jede|welche|meine|meiner|deine|deiner|seine|seiner|ihre|ihrer|unsere|unserer) Mod(?![\p{L}-])/giu;
	return text.split(/\r?\n/).flatMap((line, k) => [...line.matchAll(wrong)].map((m) => `${k + 1}: ${m[0]}`));
}

/** The files with German texts: pages, tables, guides for makers of mods. */
function germanFiles() {
	const inside = (dir, wanted) => readdirSync(dir, { recursive: true }).filter((n) => wanted.test(n)).map((n) => join(dir, n));
	const at = (path) => fileURLToPath(new URL(path, import.meta.url));
	return [...inside(join(DOCS, 'de'), PAGE), ...inside(at('../src/data/'), /\.json$/), ...inside(at('../../docs/modding/'), /\.de\.md$/)];
}

if (import.meta.main) {
	const en = pages(DOCS, ['de']);
	const de = pages(join(DOCS, 'de'));
	const missingDe = [...en].filter((p) => !de.has(p));
	const missingEn = [...de].filter((p) => !en.has(p));
	const words = germanFiles().flatMap((f) => feminineMods(readFileSync(f, 'utf8')).map((hit) => `${relative(process.cwd(), f)}:${hit}`));

	for (const p of missingDe) console.error(`i18n: German page missing for ${p} (add src/content/docs/de/${p}.md[x])`);
	for (const p of missingEn) console.error(`i18n: English page missing for de/${p} (add src/content/docs/${p}.md[x])`);
	for (const w of words) console.error(`i18n: ${w} (in German it is "der Mod")`);
	if (missingDe.length || missingEn.length || words.length) process.exit(1);
	console.log(`i18n ok: ${en.size} pages in English and German`);
}
