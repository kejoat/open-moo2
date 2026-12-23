// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: seeds functions the auto-analysis misses. The Watcom code generator starts register-convention functions
// with a push run (push ebx, push ecx, push edx [, push esi, push edi, push ebp]) and ends with a ret; nothing calls
// many of them directly, so Ghidra's default prologue patterns (push ebp / mov ebp,esp) never find them.
// Only undefined bytes right after the end of a defined instruction/data run are tried; a seed counts only if the
// disassembly reaches a RET without hitting bad bytes. Run, then re-run auto-analysis (calls inside the seeds follow).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;
import java.util.*;

public class SeedFunctions extends GhidraScript {
	@Override
	protected void run() throws Exception {
		MemoryBlock b = currentProgram.getMemory().getBlock("cseg1");
		Memory mem = currentProgram.getMemory();
		Listing lst = currentProgram.getListing();
		int seeded = 0, tried = 0, skipped = 0;
		Address a = b.getStart();
		boolean prevDefined = true;
		while (a != null && a.compareTo(b.getEnd()) <= 0) {
			CodeUnit cu = lst.getCodeUnitContaining(a);
			if (cu == null) break;
			boolean defined = cu instanceof Instruction || (cu instanceof Data && ((Data) cu).isDefined());
			if (!defined && prevDefined) {
				// start of an undefined run: skip alignment padding (0x00/0x90/0xcc), then test the prologue
				Address p = a;
				while (p.compareTo(b.getEnd()) < 0 && lst.getCodeUnitContaining(p) != null
					&& !(lst.getCodeUnitContaining(p) instanceof Instruction)) {
					int v = mem.getByte(p) & 0xff;
					if (v == 0x00 || v == 0x90 || v == 0xcc) p = p.add(1); else break;
				}
				if (behindStackCheckPrologue(lst, p)) skipped++;
				else if (looksLikePrologue(mem, p)) {
					tried++;
					if (disassemble(p)) { if (createFunction(p, null) != null) seeded++; }
				}
			}
			prevDefined = defined;
			a = cu.getMaxAddress().add(1);
		}
		println("SEED tried=" + tried + " functions_created=" + seeded + " skipped_behind_prologue=" + skipped);
	}

	// A real entry is not 2-15 bytes behind the start of a function whose first instructions are `push size; call
	// stack_check`: that is the rest of the prologue (register pushes) of a body that was cut after the call.
	private boolean behindStackCheckPrologue(Listing lst, Address p) {
		Instruction prev = lst.getInstructionBefore(p);
		if (prev == null || !prev.getFlowType().isCall()) return false;
		Function f = currentProgram.getFunctionManager().getFunctionContaining(prev.getAddress());
		return f != null && p.subtract(f.getEntryPoint()) < 16;
	}

	// Whether the bytes look like the start of a Watcom function.
	private boolean looksLikePrologue(Memory mem, Address p) throws Exception {
		int b0 = mem.getByte(p) & 0xff, b1 = mem.getByte(p.add(1)) & 0xff;
		// push ebx/ecx/edx/esi/edi/ebp in ascending Watcom order, at least two of them
		return (b0 == 0x53 && (b1 == 0x51 || b1 == 0x52 || b1 == 0x56 || b1 == 0x57 || b1 == 0x55))
			|| (b0 == 0x51 && (b1 == 0x52 || b1 == 0x56 || b1 == 0x57 || b1 == 0x55))
			|| (b0 == 0x52 && (b1 == 0x56 || b1 == 0x57 || b1 == 0x55))
			|| (b0 == 0x56 && (b1 == 0x57 || b1 == 0x55))
			|| (b0 == 0x6a && (mem.getByte(p.add(2)) & 0xff) == 0xe8); // push imm8 + call __CHK (stack check)
	}
}
