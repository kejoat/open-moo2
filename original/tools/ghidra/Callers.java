// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: print the number of references to each given hex address and the first few callers.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;

public class Callers extends GhidraScript {
	@Override
	protected void run() throws Exception {
		for (String s : getScriptArgs()) {
			Address a = toAddr(Long.parseLong(s, 16));
			Reference[] refs = getReferencesTo(a);
			StringBuilder sb = new StringBuilder();
			for (int i = 0; i < Math.min(6, refs.length); i++) {
				Function f = getFunctionContaining(refs[i].getFromAddress());
				sb.append(refs[i].getFromAddress()).append("(").append(f == null ? "-" : f.getEntryPoint().toString()).append(") ");
			}
			Function self = getFunctionAt(a);
			println("REFS " + a + " count=" + refs.length + " func=" + (self != null) + " : " + sb);
		}
	}
}
