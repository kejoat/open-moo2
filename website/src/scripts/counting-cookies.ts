// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Removes the cookies of Google Analytics that this site has set (#1897): after a no, and when the service was switched off.

/** `path` is the folder of this site: cookies of other sites under the same host name lie elsewhere and stay. */
export function removeGoogleCookies(path: string): void {
	for (const part of document.cookie.split(';')) {
		const name = part.split('=')[0].trim();
		if (name !== '_ga' && !name.startsWith('_ga_')) continue;
		for (const domain of ['', `;domain=${location.hostname}`]) document.cookie = `${name}=;path=${path}${domain};max-age=0;secure`;
	}
}
