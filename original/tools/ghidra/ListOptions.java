// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: prints the analysis option names of the program.
import ghidra.app.script.GhidraScript;
import ghidra.framework.options.Options;

public class ListOptions extends GhidraScript {
	@Override
	protected void run() throws Exception {
		Options o = currentProgram.getOptions(ghidra.program.model.listing.Program.ANALYSIS_PROPERTIES);
		for (String s : o.getOptionNames()) if (s.toLowerCase().contains("return")) println("OPT " + s + " = " + o.getValueAsString(s));
	}
}
