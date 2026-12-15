// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: Ghidra flags dozens of ordinary Watcom functions as non-returning (e.g. a 4-line function that ends in
// RET) and stops disassembly after every call to them. This clears all non-return flags and disassembles the
// fall-through of each call site. It also clears the CALL_RETURN flow overrides the analysis set at calls while the
// wrong flags were still on (otherwise a function body ends right after `call stack_check`).
// Wrongly cleared flags (a real exit routine) only cost some junk after its calls.
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.util.*;

public class ClearNoReturn extends GhidraScript {
	@Override
	protected void run() throws Exception {
		List<Function> flagged = new ArrayList<>();
		for (Function f : currentProgram.getFunctionManager().getFunctions(true)) if (f.hasNoReturn()) flagged.add(f);
		int sites = 0;
		for (Function f : flagged) {
			f.setNoReturn(false);
			for (Reference r : getReferencesTo(f.getEntryPoint())) {
				if (!r.getReferenceType().isCall()) continue;
				Instruction i = getInstructionAt(r.getFromAddress());
				if (i == null) continue;
				Address ft = i.getMaxAddress().add(1); // getFallThrough() is null while the call is still flagged
				if (ft != null && getInstructionAt(ft) == null && disassemble(ft)) sites++;
			}
		}
		int overrides = 0, refit = 0;
		Set<Function> touched = new LinkedHashSet<>();
		FunctionManager fm = currentProgram.getFunctionManager();
		for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
			if (ins.getFlowOverride() != FlowOverride.CALL_RETURN || !ins.getFlowType().isCall()) continue;
			Address[] to = ins.getFlows();
			Function callee = to.length == 1 ? fm.getFunctionAt(to[0]) : null;
			if (callee == null || callee.hasNoReturn()) continue;
			ins.setFlowOverride(FlowOverride.NONE);
			overrides++;
			Function owner = fm.getFunctionContaining(ins.getAddress());
			if (owner != null) touched.add(owner);
			Address fall = ins.getFallThrough();
			if (fall != null && getInstructionAt(fall) == null) disassemble(fall);
		}
		// the bodies that ended at a cut call must grow over the code behind it
		for (Function f : touched) if (CreateFunctionCmd.fixupFunctionBody(currentProgram, f, monitor)) refit++;
		println("CLEARNORETURN bodies_refit=" + refit + " overrides_cleared=" + overrides + " functions=" + flagged.size() + " call_sites_disassembled=" + sites);
	}
}
