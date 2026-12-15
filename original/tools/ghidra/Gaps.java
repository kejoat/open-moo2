// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: list the N largest runs of undefined bytes in the code object.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.MemoryBlock;
import java.util.*;

public class Gaps extends GhidraScript {
	@Override
	protected void run() throws Exception {
		MemoryBlock b = currentProgram.getMemory().getBlock("cseg1");
		List<long[]> gaps = new ArrayList<>();
		long start = -1, len = 0;
		Address a = b.getStart();
		while (a != null && a.compareTo(b.getEnd()) <= 0) {
			CodeUnit cu = currentProgram.getListing().getCodeUnitContaining(a);
			if (cu == null) break;
			boolean undef = !(cu instanceof Instruction) && !(cu instanceof Data && ((Data) cu).isDefined());
			if (undef) { if (start < 0) start = a.getOffset(); len += cu.getLength(); }
			else if (start >= 0) { gaps.add(new long[] { start, len }); start = -1; len = 0; }
			a = cu.getMaxAddress().add(1);
		}
		gaps.sort((x, y) -> Long.compare(y[1], x[1]));
		println("GAPS " + gaps.size());
		for (int i = 0; i < Math.min(12, gaps.size()); i++) println("GAP " + Long.toHexString(gaps.get(i)[0]) + " len=" + gaps.get(i)[1]);
	}
}
