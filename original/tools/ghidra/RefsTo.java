// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: list all references to each given hex address with the enclosing function and the N instructions before
// the reference. Args: <N> <hexAddr>... Console output only (analysis aid, never commit listings).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.Reference;

public class RefsTo extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		int n = Integer.parseInt(a[0]);
		for (int i = 1; i < a.length; i++) {
			Address t = toAddr(Long.parseLong(a[i], 16));
			for (Reference r : getReferencesTo(t)) {
				Function f = getFunctionContaining(r.getFromAddress());
				StringBuilder sb = new StringBuilder();
				Instruction ins = getInstructionAt(r.getFromAddress());
				Instruction p = ins;
				java.util.ArrayList<String> prev = new java.util.ArrayList<>();
				for (int k = 0; k < n && p != null; k++) { p = p.getPrevious(); if (p != null) prev.add(0, p.toString()); }
				println("REF " + t + " from " + r.getFromAddress() + " fn " + (f == null ? "-" : f.getEntryPoint().toString()) + " | " + String.join("; ", prev));
			}
		}
	}
}
