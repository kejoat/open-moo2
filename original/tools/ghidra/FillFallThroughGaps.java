// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: a few thousand instructions fall through into (or jump to) bytes that are not an instruction (undefined bytes in the
// middle of straight-line code, e.g. `66 c7 05 <addr> <imm16>` right behind another instruction), which cuts function
// bodies short. Cause: a data word that looks like a code address made Ghidra disassemble junk starting in the middle
// of the real instruction ("conflicting instruction" error bookmark), so the real one is refused. This clears such a
// junk instruction (or defined data) when it belongs to no function, disassembles the fall-through target and repeats; then it refits all
// function bodies. Counts only.
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import java.util.*;
import java.util.regex.*;

public class FillFallThroughGaps extends GhidraScript {
	private static final Pattern CONFLICT = Pattern.compile("conflicting (instruction|data) at ([0-9a-fA-F]+)");

	@Override
	protected void run() throws Exception {
		Listing l = currentProgram.getListing();
		FunctionManager fm = currentProgram.getFunctionManager();
		AddressSetView code = currentProgram.getMemory().getBlock("cseg1") == null ? currentProgram.getMemory() : new AddressSet(currentProgram.getMemory().getBlock("cseg1").getStart(), currentProgram.getMemory().getBlock("cseg1").getEnd());
		int total = 0, cleared = 0, failed = 0, rounds = 0;
		for (; rounds < 20; rounds++) {
			List<Address> gaps = new ArrayList<>();
			for (Instruction ins : l.getInstructions(true)) {
				Address ft = ins.getFallThrough();
				if (ft != null && !(l.getCodeUnitAt(ft) instanceof Instruction)) gaps.add(ft);
				if (ins.getFlowType().isJump() || ins.getFlowType().isCall()) // branch and call targets that were never disassembled
					for (Address t : ins.getFlows())
						if (code.contains(t) && !(l.getCodeUnitAt(t) instanceof Instruction)) gaps.add(t);
			}
			if (gaps.isEmpty()) break;
			int before = total;
			for (Address a : gaps) {
				for (int tries = 0; tries < 8 && getInstructionAt(a) == null; tries++) {
					disassemble(a);
					if (getInstructionAt(a) != null) break;
					Address junk = null;
					boolean data = false;
					for (Bookmark b : currentProgram.getBookmarkManager().getBookmarks(a)) {
						Matcher m = CONFLICT.matcher(b.getComment());
						if (m.find()) { data = m.group(1).equals("data"); junk = toAddr(Long.parseLong(m.group(2), 16)); }
					}
					if (junk == null) break;
					if (data) { // defined data (often a bogus address table) on bytes that execution falls into
						Data d = l.getDataContaining(junk);
						if (d == null || d.getLength() > 64) break;
						clearListing(d.getMinAddress(), d.getMaxAddress());
					} else {
						Instruction ji = getInstructionAt(junk);
						if (ji == null || fm.getFunctionContaining(junk) != null) break;
						clearListing(junk, ji.getMaxAddress());
					}
					cleared++;
				}
				if (getInstructionAt(a) != null) total++;
				else failed++;
			}
			if (total == before) break;
		}
		int refit = 0;
		for (Function f : fm.getFunctions(true)) // a gap at the end of a body has no owner yet: refit them all
			if (CreateFunctionCmd.fixupFunctionBody(currentProgram, f, monitor)) refit++;
		println("FILLGAPS disassembled=" + total + " conflicts_cleared=" + cleared + " failed=" + failed + " rounds=" + rounds + " bodies_refit=" + refit);
	}
}
