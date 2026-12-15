// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: Watcom compiles dense `switch` statements to `jmp dword ptr cs:[reg + table]` with the table of 32-bit
// code addresses in the code object. Ghidra leaves that jump without targets, so every case block behind the first
// unconditional jump stays undisassembled and the function body ends far too early. This finds those jumps, reads the
// table (length from the nearest preceding `cmp reg, imm`, otherwise while the entries point into the same code
// neighbourhood), makes the table a pointer array, adds the computed-jump references and disassembles the case blocks.
// Counts only. Run before FillFallThroughGaps.java.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;
import ghidra.program.model.symbol.*;
import java.util.*;

public class SwitchTables extends GhidraScript {
	@Override
	protected void run() throws Exception {
		Listing l = currentProgram.getListing();
		ghidra.program.model.mem.MemoryBlock cb = currentProgram.getMemory().getBlock("cseg1");
		AddressSet code = new AddressSet(cb.getStart(), cb.getEnd());
		int tables = 0, targets = 0, noTable = 0;
		for (int round = 0; round < 6; round++) {
			int before = tables;
			List<Instruction> jumps = new ArrayList<>();
			for (Instruction ins : l.getInstructions(true))
				if (ins.getFlowType().isComputed() && ins.getFlowType().isJump() && ins.getNumOperands() == 1 && ins.getOperandRefType(0) != null
					&& ins.getMnemonicString().equals("JMP") && ins.getRegister(0) == null) jumps.add(ins);
			for (Instruction ins : jumps) {
				Address tab = null;
				for (Object o : ins.getOpObjects(0)) {
					long v = o instanceof Scalar ? ((Scalar) o).getUnsignedValue() : o instanceof Address ? ((Address) o).getOffset() : -1;
					if (v >= 0 && code.contains(toAddr(v))) tab = toAddr(v);
				}
				if (tab == null) continue;
				int max = 4096;
				Instruction p = ins;
				for (int k = 0; k < 8 && (p = p.getPrevious()) != null; k++) {
					boolean cmp = p.getMnemonicString().equals("CMP"); // dense switch: cmp reg,N / ja default
					boolean ecx = p.getMnemonicString().equals("MOV") && p.getRegister(0) != null && p.getRegister(0).getName().equals("ECX"); // sparse: mov ecx,N / repne scasw
					if ((cmp || ecx) && p.getNumOperands() == 2 && p.getScalar(1) != null) { max = (int) p.getScalar(1).getUnsignedValue() + 1; break; }
				}
				if (max > 4096) max = 4096;
				Address fnStart = ins.getAddress();
				Function fn = currentProgram.getFunctionManager().getFunctionContaining(ins.getAddress());
				if (fn != null) fnStart = fn.getEntryPoint();
				List<Address> ts = new ArrayList<>();
				for (int i = 0; i < max; i++) {
					Address e = tab.add(4L * i);
					long v = currentProgram.getMemory().getInt(e) & 0xffffffffL;
					Address t = toAddr(v);
					boolean near = code.contains(t) && Math.abs(t.getOffset() - ins.getAddress().getOffset()) < 0x8000 && t.getOffset() > fnStart.getOffset() - 0x100;
					if (!near) break;
					ts.add(t);
				}
				if (ts.isEmpty()) { noTable++; continue; }
				Address end = tab.add(4L * ts.size() - 1);
				boolean clash = false;
				for (Instruction x : l.getInstructions(new AddressSet(tab, end), true)) { clash = true; break; }
				if (clash) { noTable++; continue; }
				clearListing(tab, end);
				for (int i = 0; i < ts.size(); i++) createData(tab.add(4L * i), PointerDataType.dataType);
				for (Address t : ts) {
					ins.addOperandReference(0, t, RefType.COMPUTED_JUMP, SourceType.ANALYSIS);
					if (getInstructionAt(t) == null) disassemble(t);
					targets++;
				}
				tables++;
			}
			if (tables == before) break;
		}
		println("SWITCH tables=" + tables + " case_targets=" + targets + " rejected=" + noTable);
	}

}
