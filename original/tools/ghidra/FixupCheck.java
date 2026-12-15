// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: counts instructions whose absolute memory operand lies below the first object (a sign that a
// data fixup of the LE loader was not applied; real data lives at 0x170000+).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;

public class FixupCheck extends GhidraScript {
	@Override
	protected void run() throws Exception {
		java.util.regex.Pattern p = java.util.regex.Pattern.compile("\\[0x000[0-5][0-9a-f]{4}\\]");
		java.util.regex.Pattern q = java.util.regex.Pattern.compile("\\[0x001[7-9a-c][0-9a-f]{4}\\]");
		int low = 0, ok = 0, total = 0;
		InstructionIterator it = currentProgram.getListing().getInstructions(true);
		while (it.hasNext()) {
			Instruction i = it.next();
			total++;
			String s = i.toString();
			if (p.matcher(s).find()) { low++; if (low <= 5) println("LOWREF " + i.getAddress() + " " + s); }
			else if (q.matcher(s).find()) ok++;
		}
		println("FIXUPCHECK instr=" + total + " abs_mem_operand_in_dseg=" + ok + " abs_mem_operand_below_dseg_base=" + low);
	}
}
