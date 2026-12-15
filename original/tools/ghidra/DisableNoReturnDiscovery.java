// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own pre-script: switches off Ghidra's "Non-Returning Functions - Discovered" analyzer for this import. Watcom code
// (register convention, error helpers with hundreds of callers, tail calls) makes it flag ordinary functions as
// non-returning and set CALL_RETURN overrides at their calls, which cut function bodies. ClearNoReturn.java stays as
// the safety net.
import ghidra.app.script.GhidraScript;

public class DisableNoReturnDiscovery extends GhidraScript {
	@Override
	protected void run() throws Exception {
		setAnalysisOption(currentProgram, "Non-Returning Functions - Discovered", "false");
		println("NORETURN-DISCOVERY off");
	}
}
