// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: ranks functions without a prototype by the number of distinct call sites and guesses the register use
// (Watcom order EAX, EDX, EBX, ECX): a register is a parameter when the body reads it before writing it (must-written dataflow over the body; pushes and pops of saved registers are skipped), and
// the routine returns a value in EAX when most call sites read EAX before writing it again. Prints one line per
// routine for local analysis (do not commit the output). Args: [count=60] [out-file]
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class TopCalled extends GhidraScript {
	private static final String[] ORDER = { "EAX", "EDX", "EBX", "ECX" };

	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		int want = a.length > 0 ? Integer.parseInt(a[0]) : 60;
		FunctionManager fm = currentProgram.getFunctionManager();
		List<Object[]> rows = new ArrayList<>();
		for (Function f : fm.getFunctions(true)) {
			if (f.hasCustomVariableStorage()) continue;
			Set<Address> sites = new HashSet<>();
			for (Reference r : getReferencesTo(f.getEntryPoint())) if (r.getReferenceType().isCall()) sites.add(r.getFromAddress());
			if (sites.size() < 20) continue;
			int ret = 0;
			for (Address s : sites) if (readsEaxAfter(s)) ret++;
			rows.add(new Object[] { f.getEntryPoint(), sites.size(), params(f), ret * 2 >= sites.size() ? "eax" : "void", ret });
		}
		rows.sort((x, y) -> (Integer) y[1] - (Integer) x[1]);
		PrintWriter w = a.length > 1 ? new PrintWriter(new FileWriter(a[1])) : null;
		for (int i = 0; i < rows.size() && i < want; i++) {
			Object[] r = rows.get(i);
			String line = "TOPCALLED " + r[0] + " callers=" + r[1] + " params=" + r[2] + " returns=" + r[3] + " eax_read_after=" + r[4];
			if (w != null) w.println(line); else println(line);
		}
		if (w != null) w.close();
	}

	// Whether the code after a call reads EAX before writing it.
	private boolean readsEaxAfter(Address call) {
		Instruction i = getInstructionAt(call);
		for (int k = 0; k < 6 && i != null; k++) {
			i = i.getNext();
			if (i == null) return false;
			for (Object o : i.getInputObjects()) if (o instanceof Register && overlapsEax((Register) o) && !isZeroing(i)) return true;
			for (Object o : i.getResultObjects()) if (o instanceof Register && overlapsEax((Register) o)) return false;
			if (i.getFlowType().isTerminal() || i.getFlowType().isJump() && !i.getFlowType().isConditional()) return false;
		}
		return false;
	}

	private boolean overlapsEax(Register r) { return r.getName().equals("EAX") || r.getName().equals("AX") || r.getName().equals("AL") || r.getName().equals("AH"); }

	// Whether an instruction only clears its register.
	private boolean isZeroing(Instruction i) {
		return i.getMnemonicString().equals("XOR") && i.getNumOperands() == 2 && i.getRegister(0) != null && i.getRegister(0).equals(i.getRegister(1));
	}

	/** Registers read on some path before being written (must-written sets, intersected at joins; calls write EAX). */
	private String params(Function f) {
		Map<Address, Set<String>> in = new HashMap<>();
		Deque<Address> work = new ArrayDeque<>();
		Set<String> read = new LinkedHashSet<>();
		in.put(f.getEntryPoint(), new HashSet<>());
		work.add(f.getEntryPoint());
		int steps = 0;
		while (!work.isEmpty() && steps++ < 20000) {
			Address ad = work.poll();
			Instruction i = getInstructionAt(ad);
			if (i == null || !f.getBody().contains(ad)) continue;
			Set<String> w = new HashSet<>(in.get(ad));
			String m = i.getMnemonicString();
			boolean pushPop = (m.equals("PUSH") || m.equals("POP")) && i.getRegister(0) != null;
			if (!pushPop && !isZeroing(i))
				for (Object o : i.getInputObjects()) if (o instanceof Register) { String n = full((Register) o); if (n != null && !w.contains(n)) read.add(n); }
			for (Object o : i.getResultObjects()) if (o instanceof Register) { String n = full((Register) o); if (n != null) w.add(n); }
			if (m.equals("CALL")) w.add("EAX");
			List<Address> next = new ArrayList<>();
			Address ft = i.getFallThrough();
			if (ft != null) next.add(ft);
			for (Address t : i.getFlows()) next.add(t);
			for (Address nx : next) {
				Set<String> old = in.get(nx);
				if (old == null) { in.put(nx, new HashSet<>(w)); work.add(nx); }
				else if (old.retainAll(w)) work.add(nx);
			}
		}
		StringBuilder sb = new StringBuilder();
		boolean gap = false;
		for (String r : ORDER) {
			if (read.contains(r)) { if (gap) sb.append('!'); sb.append(r).append(' '); } else gap = true;
		}
		return sb.toString().trim().replace(' ', ',');
	}

	// The full 32-bit register of a part register.
	private String full(Register r) {
		String n = r.getName();
		switch (n) {
			case "EAX": case "AX": case "AL": case "AH": return "EAX";
			case "EDX": case "DX": case "DL": case "DH": return "EDX";
			case "EBX": case "BX": case "BL": case "BH": return "EBX";
			case "ECX": case "CX": case "CL": case "CH": return "ECX";
			default: return null;
		}
	}
}
