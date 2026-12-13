// Own helper: Ghidra flags dozens of ordinary Watcom functions as non-returning (e.g. a 4-line function that ends in
// RET) and stops disassembly after every call to them. This clears all non-return flags and disassembles the
// fall-through of each call site. Wrongly cleared flags (a real exit routine) only cost some junk after its calls.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.Reference;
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
		println("CLEARNORETURN functions=" + flagged.size() + " call_sites_disassembled=" + sites);
	}
}
