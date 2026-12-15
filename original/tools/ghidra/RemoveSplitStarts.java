// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: removes false function starts that split a function behind its prologue. Watcom functions begin with
// `push size; call stack_check` and then the register pushes; Ghidra's function start analysis (push ebp / mov ebp,esp
// after those pushes) or the seeding can turn the tail of that prologue into a second function. A false start is a
// function entry less than 32 bytes behind another function's entry, reached by fall-through from the instruction
// right before it, with no call/jump/data reference. It is removed and the first function's body is refit.
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.Reference;
import java.util.*;

public class RemoveSplitStarts extends GhidraScript {
	@Override
	protected void run() throws Exception {
		FunctionManager fm = currentProgram.getFunctionManager();
		Listing lst = currentProgram.getListing();
		List<Function> all = new ArrayList<>();
		for (Function f : fm.getFunctions(true)) all.add(f);
		int removed = 0, kept = 0, refit = 0;
		Set<Function> owners = new LinkedHashSet<>();
		for (Function f : all) {
			Address e = f.getEntryPoint();
			Instruction prev = lst.getInstructionBefore(e);
			if (prev == null || prev.getFallThrough() == null || !prev.getFallThrough().equals(e)) continue;
			Function g = fm.getFunctionContaining(prev.getAddress());
			if (g == null || g == f || e.subtract(g.getEntryPoint()) >= 32 || e.compareTo(g.getEntryPoint()) <= 0) continue;
			boolean referenced = false;
			for (Reference r : getReferencesTo(e)) if (!r.getReferenceType().isFallthrough()) { referenced = true; break; }
			if (referenced) { kept++; continue; }
			fm.removeFunction(e);
			owners.add(g);
			removed++;
		}
		for (Function g : owners) {
			Function now = fm.getFunctionAt(g.getEntryPoint());
			if (now != null && CreateFunctionCmd.fixupFunctionBody(currentProgram, now, monitor)) refit++;
		}
		println("SPLIT removed=" + removed + " kept_with_references=" + kept + " bodies_refit=" + refit);
	}
}
