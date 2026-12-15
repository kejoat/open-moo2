// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: print instructions around addresses. Args: <hexAddr> <before> <after> [...] (instruction counts). Console only.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;

public class Around extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		for (int i = 0; i + 2 < a.length; i += 3) {
			Address ad = toAddr(Long.parseLong(a[i], 16));
			int before = Integer.parseInt(a[i + 1]), after = Integer.parseInt(a[i + 2]);
			Function f = getFunctionContaining(ad);
			println("== " + ad + " in " + (f == null ? "-" : f.getEntryPoint().toString()));
			Instruction ins = getInstructionContaining(ad);
			if (ins == null) { disassemble(ad); ins = getInstructionContaining(ad); }
			if (ins == null) { println("  (no instruction)"); continue; }
			for (int k = 0; k < before && ins.getPrevious() != null; k++) ins = ins.getPrevious();
			for (int k = 0; k < before + after + 1 && ins != null; k++) {
				StringBuilder refs = new StringBuilder();
				for (ghidra.program.model.symbol.Reference r : ins.getReferencesFrom())
					refs.append(" ->").append(r.getToAddress());
				println(ins.getAddress() + "  " + ins + refs);
				ins = ins.getNext();
			}
		}
	}
}
