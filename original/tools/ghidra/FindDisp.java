// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: list every instruction whose text contains one of the given hex displacements (e.g. a player-record field
// offset used as [reg+0x617]), with its function. FindImm only sees plain scalar operands, not displacements.
// Args: <out file> <hexValue>... (no 0x prefix needed). Output stays under local/ (derived from the game).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import java.io.PrintWriter;
import java.util.*;

public class FindDisp extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		List<String> want = new ArrayList<>();
		for (int i = 1; i < a.length; i++) want.add("0x" + a[i].toLowerCase().replace("0x", "") );
		int n = 0;
		try (PrintWriter w = new PrintWriter(a[0])) {
			for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
				String t = ins.toString().toLowerCase();
				for (String v : want) {
					int p = t.indexOf(v);
					// whole-number match only (0x617 must not match 0x6170)
					while (p >= 0) {
						int e = p + v.length();
						if (e >= t.length() || Character.digit(t.charAt(e), 16) < 0) {
							Function f = getFunctionContaining(ins.getAddress());
							w.println(ins.getAddress() + "," + (f == null ? "-" : f.getEntryPoint().toString()) + "," + v + "," + ins);
							n++;
							break;
						}
						p = t.indexOf(v, p + 1);
					}
				}
			}
		}
		println("FINDDISP " + n + " hits to " + a[0]);
	}
}
