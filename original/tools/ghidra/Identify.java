// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: first identification (compiler markers, entry code bytes, where LBX file names are referenced).
// Console output only (local/tmp); never commit its output wholesale.
import java.util.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.Memory;
import ghidra.program.model.symbol.*;

public class Identify extends GhidraScript {
	@Override
	protected void run() throws Exception {
		Memory mem = currentProgram.getMemory();
		Address entry = toAddr(0x10ff18);
		StringBuilder sb = new StringBuilder();
		for (int i = 0; i < 96; i++) sb.append(String.format("%02x", mem.getByte(entry.add(i)) & 0xff));
		println("ENTRYBYTES " + sb);
		// strings of interest
		String[] keys = { "WATCOM", "Watcom", "DOS/4G", "DOS/32", "Rational", "Open Watcom", "Divide Error", "Copyright", "Stack Overflow", "R6", "abnormal program" };
		Map<String, List<Address>> lbx = new TreeMap<>();
		for (Data d : currentProgram.getListing().getDefinedData(true)) {
			if (!d.hasStringValue()) continue;
			String v = String.valueOf(d.getValue());
			for (String k : keys) if (v.contains(k)) println("STR " + d.getAddress() + " [" + k + "] " + v.substring(0, Math.min(70, v.length())).replaceAll("[^\\x20-\\x7e]", "?"));
			if (v.toUpperCase().contains(".LBX")) lbx.put(v, new ArrayList<>(Arrays.asList(d.getAddress())));
		}
		println("LBXSTRINGS " + lbx.size());
		Map<Function, Integer> perFunc = new HashMap<>();
		int shown = 0;
		for (Map.Entry<String, List<Address>> e : lbx.entrySet()) {
			Address a = e.getValue().get(0);
			StringBuilder refs = new StringBuilder();
			for (Reference r : getReferencesTo(a)) {
				Function f = getFunctionContaining(r.getFromAddress());
				refs.append(r.getFromAddress()).append("(").append(f == null ? "-" : f.getEntryPoint().toString()).append(") ");
				if (f != null) perFunc.merge(f, 1, Integer::sum);
			}
			if (shown++ < 40) println("LBX " + a + " " + e.getKey().replaceAll("[^\\x20-\\x7e]", "?") + " <- " + refs);
		}
		perFunc.entrySet().stream().sorted((x, y) -> y.getValue() - x.getValue()).limit(10)
			.forEach(e -> println("LBXFUNC " + e.getKey().getEntryPoint() + " refs=" + e.getValue()));
	}
}
