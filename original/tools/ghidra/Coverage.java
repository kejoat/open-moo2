// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: how much of the code object is covered by instructions; lists the largest undefined gaps.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.MemoryBlock;
import java.util.*;

public class Coverage extends GhidraScript {
	@Override
	protected void run() throws Exception {
		MemoryBlock b = currentProgram.getMemory().getBlock("cseg1");
		long covered = 0, undefinedBytes = 0, dataBytes = 0;
		List<long[]> gaps = new ArrayList<>();
		Address a = b.getStart();
		while (a != null && a.compareTo(b.getEnd()) <= 0) {
			CodeUnit cu = currentProgram.getListing().getCodeUnitContaining(a);
			if (cu == null) break;
			long len = cu.getLength();
			if (cu instanceof Instruction) covered += len;
			else if (cu instanceof Data && ((Data) cu).isDefined()) dataBytes += len;
			else undefinedBytes += len;
			a = cu.getMaxAddress().add(1);
		}
		println("COVER instrBytes=" + covered + " definedDataBytes=" + dataBytes + " undefinedBytes=" + undefinedBytes + " of " + b.getSize());
	}
}
