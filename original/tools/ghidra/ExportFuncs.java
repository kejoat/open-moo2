// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: write "entry,size,name,callers" of every function to a CSV (arg 1: output path). Exports stay under local/.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import java.io.PrintWriter;

public class ExportFuncs extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		try (PrintWriter w = new PrintWriter(a[0])) {
			for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
				int callers = getReferencesTo(f.getEntryPoint()).length;
				w.println(f.getEntryPoint() + "," + f.getBody().getNumAddresses() + "," + f.getName() + "," + callers);
			}
		}
		println("EXPORTFUNCS done " + a[0]);
	}
}
