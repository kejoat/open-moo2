// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: decompile every function that references one of the given data addresses (e.g. a table pointer) and
// write each to <outDir>/<entry>.c. Args: <outDir> <hexAddr> [...]. Output is decompiler text of game code: keep it
// under local/ (git-ignored), never commit it; describe findings in own words instead.
import java.io.File;
import java.io.PrintWriter;
import java.util.*;

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;

public class DecompRefs extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		if (a.length < 2) {
			printerr("usage: DecompRefs.java <outDir> <hexAddr> [...]");
			return;
		}
		File out = new File(a[0]);
		out.mkdirs();
		TreeSet<Address> entries = new TreeSet<>();
		for (int i = 1; i < a.length; i++) {
			for (Reference r : getReferencesTo(toAddr(Long.parseLong(a[i], 16)))) {
				Function f = getFunctionContaining(r.getFromAddress());
				if (f != null) entries.add(f.getEntryPoint());
			}
		}
		println("DECOMPREFS " + entries.size() + " functions");
		DecompInterface di = new DecompInterface();
		di.openProgram(currentProgram);
		int ok = 0;
		for (Address e : entries) {
			File file = new File(out, e.toString().replaceFirst("^0+", "") + ".c");
			if (file.exists()) continue;
			DecompileResults r = di.decompileFunction(getFunctionAt(e), 60, monitor);
			if (!r.decompileCompleted()) continue;
			try (PrintWriter w = new PrintWriter(file, "UTF-8")) {
				w.println("// function " + e);
				w.print(r.getDecompiledFunction().getC());
			}
			ok++;
		}
		println("DECOMPREFS wrote " + ok + " files to " + out);
		di.dispose();
	}
}
