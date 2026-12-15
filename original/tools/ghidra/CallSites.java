// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: write "site,target,function" of every direct call instruction to a CSV (arg 1: output path). Exports stay under local/.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.PrintWriter;

public class CallSites extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		try (PrintWriter w = new PrintWriter(a[0])) {
			for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
				InstructionIterator it = currentProgram.getListing().getInstructions(f.getBody(), true);
				while (it.hasNext()) {
					Instruction ins = it.next();
					if (!ins.getFlowType().isCall()) continue;
					for (Reference r : ins.getReferencesFrom())
						if (r.getReferenceType().isCall())
							w.println(ins.getAddress() + "," + r.getToAddress() + "," + f.getEntryPoint());
				}
			}
		}
		println("CALLSITES done");
	}
}
