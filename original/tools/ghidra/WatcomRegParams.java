// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own script: gives every routine in an address range that has no custom prototype yet a Watcom register prototype
// derived from its code: parameters in the order EAX, EDX, EBX, ECX (a register counts when the body reads it before
// writing it on some path; the registers before the last one read are parameters too), named p1..pn, type int; the
// returned number is an int in EAX when most call sites read EAX right after the call. This makes the decompiler pass the third
// argument in EBX instead of ECX (the gcc regparm3 default of the loader). Same register analysis as TopCalled.java.
// Args: <startHex> <endHex> [dry]. Use it on private project copies (local\ghidra\<task>), not on the shared one.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.util.*;

public class WatcomRegParams extends GhidraScript {
	private static final String[] ORDER = { "EAX", "EDX", "EBX", "ECX" };

	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		if (a.length < 2) throw new IllegalArgumentException("usage: WatcomRegParams.java <startHex> <endHex> [dry]");
		Address lo = toAddr(Long.parseLong(a[0], 16)), hi = toAddr(Long.parseLong(a[1], 16));
		boolean dry = a.length > 2 && a[2].equals("dry");
		int ok = 0, skipped = 0, failed = 0;
		int tx = currentProgram.startTransaction("Watcom register params");
		try {
			for (Function f : currentProgram.getFunctionManager().getFunctions(lo, true)) {
				if (f.getEntryPoint().compareTo(hi) > 0) break;
				if (f.hasCustomVariableStorage()) { skipped++; continue; }
				int n = paramCount(f);
				boolean ret = returnsValue(f);
				if (dry) { println("REGPARAMS " + f.getEntryPoint() + " params=" + n + " ret=" + ret); ok++; continue; }
				try {
					List<Variable> params = new ArrayList<>();
					for (int k = 0; k < n; k++)
						params.add(new ParameterImpl("p" + (k + 1), IntegerDataType.dataType,
							new VariableStorage(currentProgram, currentProgram.getRegister(ORDER[k])), currentProgram, SourceType.USER_DEFINED));
					Variable r = ret ? new ReturnParameterImpl(IntegerDataType.dataType, new VariableStorage(currentProgram, currentProgram.getRegister("EAX")), currentProgram)
						: new ReturnParameterImpl(VoidDataType.dataType, currentProgram);
					f.updateFunction(null, r, params, Function.FunctionUpdateType.CUSTOM_STORAGE, true, SourceType.USER_DEFINED);
					ok++;
				} catch (Exception x) {
					failed++;
					println("REGPARAMS failed " + f.getEntryPoint() + ": " + x);
				}
			}
		} finally {
			currentProgram.endTransaction(tx, true);
		}
		println("REGPARAMS applied=" + ok + " skipped_custom=" + skipped + " failed=" + failed);
	}

	// Whether the call sites use the routine's result.
	private boolean returnsValue(Function f) {
		int sites = 0, reads = 0;
		for (Reference r : getReferencesTo(f.getEntryPoint())) {
			if (!r.getReferenceType().isCall()) continue;
			sites++;
			if (readsEaxAfter(r.getFromAddress())) reads++;
		}
		return sites > 0 && reads * 2 >= sites;
	}

	// Whether the code after a call reads EAX before writing it.
	private boolean readsEaxAfter(Address call) {
		Instruction i = getInstructionAt(call);
		for (int k = 0; k < 6 && i != null; k++) {
			i = i.getNext();
			if (i == null) return false;
			for (Object o : i.getInputObjects()) if (o instanceof Register && "EAX".equals(full((Register) o)) && !isZeroing(i)) return true;
			for (Object o : i.getResultObjects()) if (o instanceof Register && "EAX".equals(full((Register) o))) return false;
			if (i.getFlowType().isTerminal() || i.getFlowType().isJump() && !i.getFlowType().isConditional()) return false;
		}
		return false;
	}

	// Whether an instruction only clears its register.
	private boolean isZeroing(Instruction i) {
		return i.getMnemonicString().equals("XOR") && i.getNumOperands() == 2 && i.getRegister(0) != null && i.getRegister(0).equals(i.getRegister(1));
	}

	/** Number of register parameters: index of the last register read before written, plus one. */
	private int paramCount(Function f) {
		Map<Address, Set<String>> in = new HashMap<>();
		Deque<Address> work = new ArrayDeque<>();
		Set<String> read = new HashSet<>();
		in.put(f.getEntryPoint(), new HashSet<>());
		work.add(f.getEntryPoint());
		int steps = 0;
		while (!work.isEmpty() && steps++ < 40000) {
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
		int n = 0;
		for (int k = 0; k < ORDER.length; k++) if (read.contains(ORDER[k])) n = k + 1;
		return n;
	}

	// The full 32-bit register of a part register.
	private String full(Register r) {
		switch (r.getName()) {
			case "EAX": case "AX": case "AL": case "AH": return "EAX";
			case "EDX": case "DX": case "DL": case "DH": return "EDX";
			case "EBX": case "BX": case "BL": case "BH": return "EBX";
			case "ECX": case "CX": case "CL": case "CH": return "ECX";
			default: return null;
		}
	}
}
