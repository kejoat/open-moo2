// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: decompile the functions containing the given hex addresses and write each to <outDir>/<addr>.c.
// Args: <outDir> <hexAddr> [<hexAddr> ...]. Output is decompiler text of game code: keep it under local/ (git-ignored),
// never commit it; describe findings in own words instead.
import java.io.File;
import java.io.PrintWriter;

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;

public class Decompile extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		if (a.length < 2) {
			printerr("usage: Decompile.java <outDir> <hexAddr> [...]");
			return;
		}
		File out = new File(a[0]);
		out.mkdirs();
		DecompInterface di = new DecompInterface();
		di.openProgram(currentProgram);
		for (int i = 1; i < a.length; i++) {
			Address ad = toAddr(Long.parseLong(a[i], 16));
			Function f = getFunctionContaining(ad);
			if (f == null) {
				// not covered by the analysis: treat the address as a function entry (pass entries for such code)
				disassemble(ad);
				f = createFunction(ad, null);
			}
			if (f == null) {
				println("DECOMP " + ad + ": no function contains this address and none could be created there");
				continue;
			}
			DecompileResults r = di.decompileFunction(f, 120, monitor);
			if (!r.decompileCompleted()) {
				println("DECOMP " + ad + ": failed in " + f.getEntryPoint() + ": " + r.getErrorMessage());
				continue;
			}
			File file = new File(out, a[i] + ".c");
			try (PrintWriter w = new PrintWriter(file, "UTF-8")) {
				w.println("// function " + f.getEntryPoint() + " (contains " + ad + ")");
				w.print(r.getDecompiledFunction().getC());
			}
			println("DECOMP " + ad + " -> " + file + " (function " + f.getEntryPoint() + ", " + f.getBody().getNumAddresses() + " bytes)");
		}
		di.dispose();
	}
}
