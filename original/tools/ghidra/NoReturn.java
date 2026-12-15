// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: list functions Ghidra flagged as non-returning, with their caller counts.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;

public class NoReturn extends GhidraScript {
	@Override
	protected void run() throws Exception {
		int n = 0;
		for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
			if (f.hasNoReturn()) { n++; if (n <= 15) println("NORETURN " + f.getEntryPoint() + " callers=" + getReferencesTo(f.getEntryPoint()).length); }
		}
		println("NORETURN_TOTAL " + n);
	}
}
