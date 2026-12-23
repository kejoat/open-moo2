// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own script: seeds function starts from the local symbol CSV written by original/tools/watcomdbg.py (--csv).
// Args: <symbols.csv> [names]. Without "names" only the START ADDRESSES are used (functions get Ghidra's default
// names, nothing from the game's debug names enters the project). With "names" the symbol name is applied too:
// only for git-ignored local projects, never for anything that is published.
// Seeds code symbols (kind=code) that are in the Watcom register-call style (trailing '_') or already disassembled.
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.SourceType;
import java.io.*;
import java.util.*;

public class SeedFromSymbols extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		if (a.length < 1) throw new IllegalArgumentException("usage: SeedFromSymbols.java <symbols.csv> [names]");
		boolean names = a.length > 1 && a[1].equalsIgnoreCase("names");
		FunctionManager fm = currentProgram.getFunctionManager();
		int created = 0, existing = 0, skipped = 0, renamed = 0;
		try (BufferedReader r = new BufferedReader(new FileReader(a[0]))) {
			List<String> head = split(r.readLine());
			int cA = head.indexOf("address"), cK = head.indexOf("kind"), cN = head.indexOf("name");
			if (cA < 0 || cK < 0 || cN < 0) throw new IllegalArgumentException("CSV header lacks address/kind/name: " + head);
			for (String line; (line = r.readLine()) != null;) {
				List<String> f = split(line);
				if (f.get(cA).isEmpty() || !f.get(cK).equals("code")) continue;
				Address ad = toAddr(Long.decode(f.get(cA)));
				if (currentProgram.getMemory().getBlock(ad) == null) continue;
				String name = f.get(cN);
				Function fn = fm.getFunctionAt(ad);
				if (fn != null) {
					existing++;
					if (names && fn.getSymbol().getSource() == SourceType.DEFAULT && !name.startsWith("_")) { fn.setName(name, SourceType.IMPORTED); renamed++; }
					continue;
				}
				boolean call = name.endsWith("_");
				if (!call && getInstructionAt(ad) == null) { skipped++; continue; }
				if (getInstructionAt(ad) == null) {
					if (getDataAt(ad) != null && currentProgram.getListing().getDefinedDataAt(ad) != null) { skipped++; continue; }
					new DisassembleCommand(new AddressSet(ad), null, true).applyTo(currentProgram, monitor);
				}
				CreateFunctionCmd cmd = new CreateFunctionCmd(names ? name : null, ad, null, names ? SourceType.IMPORTED : SourceType.DEFAULT);
				if (cmd.applyTo(currentProgram, monitor) && cmd.getFunction() != null) created++; else skipped++;
			}
		}
		println("SEEDSYM created=" + created + " already_functions=" + existing + " renamed=" + renamed + " skipped=" + skipped);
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
