// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: print disassembly. Args: <startAddr> <count> [<startAddr> <count> ...] (hex addresses, instruction counts).
// Console output only; for own analysis in local/tmp, never commit listings.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;

public class Disasm extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		for (int i = 0; i + 1 < a.length; i += 2) {
			Address ad = toAddr(Long.parseLong(a[i], 16));
			int n = Integer.parseInt(a[i + 1]);
			println("== " + ad);
			Instruction ins = getInstructionAt(ad);
			if (ins == null) { disassemble(ad); ins = getInstructionAt(ad); }
			for (int k = 0; k < n && ins != null; k++) {
				StringBuilder refs = new StringBuilder();
				for (ghidra.program.model.symbol.Reference r : ins.getReferencesFrom())
					if (r.getReferenceType().isCall() || r.getReferenceType().isJump()) refs.append(" ->").append(r.getToAddress());
				println(ins.getAddress() + "  " + ins + refs);
				ins = ins.getNext();
			}
		}
	}
}
