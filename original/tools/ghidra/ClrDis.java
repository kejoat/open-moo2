// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: print disassembly after clearing the listing in the given ranges (a mis-disassembled gap); console output only.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;

public class ClrDis extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		for (int i = 0; i + 1 < a.length; i += 2) {
			Address s = toAddr(Long.parseLong(a[i], 16));
			Address e = toAddr(Long.parseLong(a[i+1], 16));
			clearListing(s, e);
			disassemble(s);
			Instruction ins = getInstructionAt(s);
			println("== " + s);
			while (ins != null && ins.getAddress().compareTo(e) <= 0) {
				StringBuilder refs = new StringBuilder();
				for (ghidra.program.model.symbol.Reference r : ins.getReferencesFrom())
					if (r.getReferenceType().isCall() || r.getReferenceType().isJump()) refs.append(" ->").append(r.getToAddress());
				println(ins.getAddress() + "  " + ins + refs);
				ins = ins.getNext();
			}
		}
	}
}
