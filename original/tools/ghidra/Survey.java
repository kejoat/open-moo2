// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: first identification of the loaded LE (blocks, entry point, function and string counts).
// Output goes to the console only; do not commit it (it describes game code layout in bulk).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.*;

public class Survey extends GhidraScript {
	@Override
	protected void run() throws Exception {
		println("LANG " + currentProgram.getLanguageID() + " / " + currentProgram.getCompilerSpec().getCompilerSpecID());
		for (MemoryBlock b : currentProgram.getMemory().getBlocks()) {
			println("BLOCK " + b.getName() + " " + b.getStart() + "-" + b.getEnd() + " size=0x" + Long.toHexString(b.getSize())
				+ " " + (b.isRead() ? "r" : "-") + (b.isWrite() ? "w" : "-") + (b.isExecute() ? "x" : "-"));
		}
		ghidra.program.model.address.AddressIterator ep = currentProgram.getSymbolTable().getExternalEntryPointIterator();
		while (ep.hasNext()) println("ENTRY " + ep.next());
		int nf = 0;
		for (Function f : currentProgram.getFunctionManager().getFunctions(true)) nf++;
		println("FUNCTIONS " + nf);
		println("INSTRUCTIONS " + currentProgram.getListing().getNumInstructions());
		println("DEFINED_DATA " + currentProgram.getListing().getNumDefinedData());
	}
}
