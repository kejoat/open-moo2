// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: list every call site of the given functions with the few instructions before each call, so constant
// register arguments (Watcom passes EAX, EDX, EBX, ECX) can be read off. Args: <hexAddr> [<before>=6] [...].
// Console output only; for own analysis in local/tmp, never commit listings.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.symbol.Reference;

public class CallArgs extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		int before = 6;
		for (String s : a) {
			if (s.startsWith("n=")) {
				before = Integer.parseInt(s.substring(2));
			}
		}
		for (String s : a) {
			if (s.startsWith("n=")) {
				continue;
			}
			Address target = toAddr(Long.parseLong(s, 16));
			int n = 0;
			for (Reference r : getReferencesTo(target)) {
				if (!r.getReferenceType().isCall()) {
					continue;
				}
				n++;
				Address from = r.getFromAddress();
				Function f = getFunctionContaining(from);
				println("CALL " + target + " from " + from + " in " + (f == null ? "?" : f.getEntryPoint() + " " + f.getName()));
				Instruction ins = getInstructionAt(from);
				Instruction[] prev = new Instruction[before];
				Instruction p = ins;
				for (int i = 0; i < before && p != null; i++) {
					p = p.getPrevious();
					prev[i] = p;
				}
				for (int i = before - 1; i >= 0; i--) {
					if (prev[i] != null) {
						println("   " + prev[i].getAddress() + "  " + prev[i]);
					}
				}
			}
			println("TOTAL " + target + " " + n + " calls");
		}
	}
}
