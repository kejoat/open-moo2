// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: print bytes. Args: <hexAddr> <count> ...
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;

public class Bytes extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		for (int i = 0; i + 1 < a.length; i += 2) {
			Address ad = toAddr(Long.parseLong(a[i], 16));
			StringBuilder sb = new StringBuilder();
			for (int k = 0; k < Integer.parseInt(a[i + 1]); k++) sb.append(String.format("%02x", getByte(ad.add(k)) & 0xff));
			println("BYTES " + ad + " " + sb);
		}
	}
}
