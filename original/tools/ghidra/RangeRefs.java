// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: list functions that reference any address in [lo, hi) (hex args), with count.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.util.*;
public class RangeRefs extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		long lo = Long.parseLong(a[0], 16), hi = Long.parseLong(a[1], 16);
		TreeMap<String,Integer> m = new TreeMap<>();
		for (long x = lo; x < hi; x++) {
			for (Reference r : getReferencesTo(toAddr(x))) {
				Function f = getFunctionContaining(r.getFromAddress());
				String k = (f == null ? "-" : f.getEntryPoint().toString());
				m.merge(k, 1, Integer::sum);
			}
		}
		for (Map.Entry<String,Integer> e : m.entrySet()) println("RR " + e.getKey() + " " + e.getValue());
	}
}
