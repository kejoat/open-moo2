// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.PrintWriter;
import java.util.*;

// Own helper: write "entry,first,last,callees with call counts" of every function to a file (arg 1: output path).
public class CallGraph extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		try (PrintWriter w = new PrintWriter(a[0])) {
			for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
				TreeMap<String,Integer> c = new TreeMap<>();
				InstructionIterator it = currentProgram.getListing().getInstructions(f.getBody(), true);
				while (it.hasNext()) {
					Instruction ins = it.next();
					if (!ins.getFlowType().isCall()) continue;
					for (Reference r : ins.getReferencesFrom())
						if (r.getReferenceType().isCall()) c.merge(r.getToAddress().toString(), 1, Integer::sum);
				}
				StringBuilder sb = new StringBuilder();
				for (Map.Entry<String,Integer> e : c.entrySet()) sb.append(' ').append(e.getKey()).append('x').append(e.getValue());
				w.println(f.getEntryPoint() + "," + f.getBody().getMinAddress() + "," + f.getBody().getMaxAddress() + "," + sb.toString().trim());
			}
		}
		println("CALLGRAPH done");
	}
}
