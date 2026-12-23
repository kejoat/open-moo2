// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own check: compares function bodies with the routine sizes of the local symbol CSV (watcomdbg.py --csv, column size,
// only routines with local debug info). Prints counts only. Arg: <symbols.csv> [all]: "all" lists every mismatch
// (address, sizes, ranges, whether the debug size is larger) for local analysis.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import java.io.*;
import java.util.*;

public class WatcomCheck extends GhidraScript {
	@Override
	protected void run() throws Exception {
		FunctionManager fm = currentProgram.getFunctionManager();
		boolean all = getScriptArgs().length > 1 && getScriptArgs()[1].equals("all");
		int shown = 0, routines = 0, atEntry = 0, within10 = 0, exact = 0, codeSyms = 0, funcOnSym = 0;
		try (BufferedReader r = new BufferedReader(new FileReader(getScriptArgs()[0]))) {
			List<String> head = split(r.readLine());
			int cA = head.indexOf("address"), cK = head.indexOf("kind"), cS = head.indexOf("size");
			for (String line; (line = r.readLine()) != null;) {
				List<String> f = split(line);
				if (f.get(cA).isEmpty() || !f.get(cK).equals("code")) continue;
				Address ad = toAddr(Long.decode(f.get(cA)));
				Function fn = fm.getFunctionAt(ad);
				codeSyms++;
				if (fn != null) funcOnSym++;
				if (f.get(cS).isEmpty()) continue;
				routines++;
				if (fn == null) continue;
				atEntry++;
				long want = Long.parseLong(f.get(cS)), have = fn.getBody().getNumAddresses();
				if (have == want) exact++;
				if (Math.abs(have - want) * 10 <= want) within10++;
				else if (all || shown++ < 12) println("WMISS " + ad + " want=" + want + " have=" + have + " ranges=" + fn.getBody().getNumAddressRanges() + (have < want ? " short" : " long"));
			}
		}
		println("WCHECK functions=" + fm.getFunctionCount() + " code_symbols=" + codeSyms + " function_at_symbol=" + funcOnSym
			+ " sized_routines=" + routines + " with_function=" + atEntry + " body_within10pct=" + within10 + " body_exact=" + exact);
	}

	// Splits one CSV line.
	private static List<String> split(String line) {
		List<String> out = new ArrayList<>();
		StringBuilder cur = new StringBuilder();
		boolean q = false;
		for (int i = 0; i < line.length(); i++) {
			char c = line.charAt(i);
			if (q) {
				if (c == '"' && i + 1 < line.length() && line.charAt(i + 1) == '"') { cur.append('"'); i++; }
				else if (c == '"') q = false;
				else cur.append(c);
			} else if (c == '"') q = true;
			else if (c == ',') { out.add(cur.toString()); cur.setLength(0); }
			else cur.append(c);
		}
		out.add(cur.toString());
		return out;
	}
}
