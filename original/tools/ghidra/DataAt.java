// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: print the defined data/instruction at addresses. Args: hex addresses.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;

public class DataAt extends GhidraScript {
	@Override
	protected void run() throws Exception {
		for (String s : getScriptArgs()) {
			Address a = toAddr(Long.parseLong(s, 16));
			CodeUnit cu = currentProgram.getListing().getCodeUnitContaining(a);
			println("AT " + a + " " + (cu == null ? "none" : cu.getClass().getSimpleName() + " " + cu.getMinAddress() + " " + cu.getLength() + " " + cu)
				+ " refsTo=" + getReferencesTo(a).length);
		}
	}
}
