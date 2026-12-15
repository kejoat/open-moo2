// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: write every code reference into an address range as "to,from,function,instruction" (args: <out file> <lo hex> <hi hex>).
// Used to find rule tables: a table base is the target of indexed accesses. Exports stay under local/ (derived from the game).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.PrintWriter;

public class ExportDataRefs extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		Address lo = toAddr(Long.parseLong(a[1], 16)), hi = toAddr(Long.parseLong(a[2], 16));
		AddressSet range = new AddressSet(lo, hi);
		int n = 0;
		try (PrintWriter w = new PrintWriter(a[0])) {
			AddressIterator it = currentProgram.getReferenceManager().getReferenceDestinationIterator(range, true);
			while (it.hasNext()) {
				Address to = it.next();
				for (Reference r : getReferencesTo(to)) {
					Function f = getFunctionContaining(r.getFromAddress());
					Instruction ins = getInstructionAt(r.getFromAddress());
					w.println(to + "," + r.getFromAddress() + "," + (f == null ? "-" : f.getEntryPoint().toString()) + ","
						+ (ins == null ? "data" : ins.toString()));
					n++;
				}
			}
		}
		println("EXPORTDATAREFS " + n + " refs to " + a[0]);
	}
}
