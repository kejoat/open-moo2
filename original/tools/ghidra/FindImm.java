// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: list every instruction with a scalar operand equal to one of the given values, with its function.
// Args: <out file> <value>... (0x prefix = hex, else decimal). Output stays under local/ (derived from the game).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;
import java.io.PrintWriter;
import java.util.*;

public class FindImm extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		Set<Long> want = new HashSet<>();
		for (int i = 1; i < a.length; i++) want.add(Long.decode(a[i]));
		int n = 0;
		try (PrintWriter w = new PrintWriter(a[0])) {
			for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
				for (int k = 0; k < ins.getNumOperands(); k++) {
					Scalar s = ins.getScalar(k);
					if (s != null && want.contains(s.getUnsignedValue())) {
						Function f = getFunctionContaining(ins.getAddress());
						w.println(ins.getAddress() + "," + (f == null ? "-" : f.getEntryPoint().toString()) + ","
							+ s.getUnsignedValue() + "," + ins);
						n++;
					}
				}
			}
		}
		println("FINDIMM " + n + " hits to " + a[0]);
	}
}
