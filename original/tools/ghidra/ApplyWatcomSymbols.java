// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own script: applies the symbol list written by original/tools/watcomdbg.py (--csv) to the current program.
// Args: <symbols.csv> [dry|merge]   dry: only count, change nothing. merge: also repair the function bodies the
// symbols show to be cut: clear CALL_RETURN flow overrides at calls to returning functions (seen after every call to
// the stack check, which ended the caller's body after its prologue), remove the unreferenced false function starts
// less than 32 bytes behind a symbol entry (left by the import's function seeding) and refit the bodies of all named
// functions. Source type of every name: IMPORTED.
// Code symbols: rename the function at the address (default/analysis names only, user names are kept and the
// symbol is added as a label), else create a function where Ghidra already disassembled code, or at undefined bytes
// for names in the Watcom register-call style (trailing '_'); other code-segment names (data in the code object,
// cdecl helpers at undefined bytes) only get a label. Aliases at one address: one function name, the rest labels.
// Data symbols: primary label. The CSV holds names from the game: keep it and the project under local/.
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressSet;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.BufferedReader;
import java.io.FileReader;
import java.util.*;

public class ApplyWatcomSymbols extends GhidraScript {

	private static final class Sym {
		String name, kind, scope, module, signature;
	}

	private final Map<String, Integer> n = new TreeMap<>();

	// Counts for the summary at the end.
	private void count(String key) {
		n.merge(key, 1, Integer::sum);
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

	// Which of two symbols at one address names it.
	private static int rank(Sym s) {
		return s.scope.equals("public") ? 0 : s.scope.equals("static") ? 1 : 2;
	}

	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		if (a.length < 1) throw new IllegalArgumentException("usage: ApplyWatcomSymbols.java <symbols.csv> [dry]");
		boolean dry = a.length > 1 && a[1].equalsIgnoreCase("dry");
		boolean merge = a.length > 1 && a[1].equalsIgnoreCase("merge");
		TreeMap<Address, List<Sym>> code = new TreeMap<>(), data = new TreeMap<>();
		try (BufferedReader r = new BufferedReader(new FileReader(a[0]))) {
			List<String> head = split(r.readLine());
			int cA = head.indexOf("address"), cK = head.indexOf("kind"), cN = head.indexOf("name"),
				cS = head.indexOf("scope"), cM = head.indexOf("module"), cG = head.indexOf("signature");
			if (cA < 0 || cK < 0 || cN < 0 || cS < 0) throw new IllegalArgumentException("CSV header lacks address/kind/name/scope: " + head);
			for (String line; (line = r.readLine()) != null;) {
				List<String> f = split(line);
				if (f.get(cA).isEmpty()) { count("csv rows without address"); continue; }
				Sym s = new Sym();
				s.name = f.get(cN); s.kind = f.get(cK); s.scope = f.get(cS);
				s.module = cM >= 0 ? f.get(cM) : ""; s.signature = cG >= 0 ? f.get(cG) : "";
				Address ad = toAddr(Long.decode(f.get(cA)));
				if (currentProgram.getMemory().getBlock(ad) == null) { count("csv rows outside memory"); continue; }
				(s.kind.equals("code") ? code : data).computeIfAbsent(ad, k -> new ArrayList<>()).add(s);
			}
		}
		FunctionManager fm = currentProgram.getFunctionManager();
		Listing listing = currentProgram.getListing();
		int before = fm.getFunctionCount();
		int entriesNamed = 0;
		for (Function f : fm.getFunctions(true)) if (code.containsKey(f.getEntryPoint())) entriesNamed++;
		println("WATCOM functions before: " + before + ", with a code symbol at the entry: " + entriesNamed
			+ ", code symbol addresses: " + code.size() + ", data symbol addresses: " + data.size());

		int txId = dry ? -1 : currentProgram.startTransaction("Apply Watcom symbols");
		try {
			for (Map.Entry<Address, List<Sym>> e : code.entrySet()) {
				Address ad = e.getKey();
				List<Sym> names = e.getValue();
				names.sort(Comparator.comparingInt(ApplyWatcomSymbols::rank));
				if (names.size() > 1) count("code addresses with aliases");
				Sym main = names.get(0);
				Function f = fm.getFunctionAt(ad);
				boolean asLabel = false;
				if (f != null) {
					if (f.getSymbol().getSource() == SourceType.USER_DEFINED) { count("function kept its user name"); asLabel = true; }
					else { count("function renamed"); if (!dry) rename(f, main.name, ad); }
				} else {
					Instruction ins = listing.getInstructionAt(ad);
					Data d = listing.getDefinedDataAt(ad);
					if (fm.getFunctionContaining(ad) != null) count("symbol inside a Ghidra function body (split)");
					if (ins != null) {
						count("function created at disassembled code");
						if (!dry) create(ad, main.name);
					} else if (d == null && main.name.endsWith("_")) {
						count("function created at undefined bytes");
						if (!dry) {
							new DisassembleCommand(new AddressSet(ad), null, true).applyTo(currentProgram, monitor);
							create(ad, main.name);
						}
					} else {
						count(d != null ? "code symbol on defined data: label only" : "code symbol, not call style: label only");
						asLabel = true;
					}
				}
				for (int i = asLabel ? 0 : 1; i < names.size(); i++) if (!dry) label(ad, names.get(i).name, false);
				if (!dry) setPlateComment(ad, "Watcom debug info: " + main.module
					+ (main.signature.isEmpty() ? "" : "\n" + main.signature));
			}
			for (Map.Entry<Address, List<Sym>> e : data.entrySet()) {
				boolean first = true;
				for (Sym s : e.getValue()) {
					count("data label");
					if (!dry) label(e.getKey(), s.name, first);
					first = false;
				}
			}
			if (merge) mergeSplits(code);
		} finally {
			if (!dry) currentProgram.endTransaction(txId, true);
		}
		int after = fm.getFunctionCount(), named = 0, unnamed = 0;
		for (Function f : fm.getFunctions(true)) {
			if (f.getSymbol().getSource() == SourceType.IMPORTED) named++;
			else if (!code.containsKey(f.getEntryPoint())) unnamed++;
		}
		for (Map.Entry<String, Integer> e : n.entrySet()) println("WATCOM " + e.getKey() + ": " + e.getValue());
		println("WATCOM functions after: " + after + " (imported names " + named + ", without a symbol at the entry " + unnamed
			+ ")" + (dry ? " [dry run, nothing changed]" : ""));
	}

	/** See the header: clear wrong call-return overrides, remove false starts, refit the named functions' bodies. */
	private void mergeSplits(TreeMap<Address, List<Sym>> code) throws Exception {
		FunctionManager fm = currentProgram.getFunctionManager();
		for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
			if (ins.getFlowOverride() != FlowOverride.CALL_RETURN || !ins.getFlowType().isCall()) continue;
			Address[] to = ins.getFlows();
			Function callee = to.length == 1 ? fm.getFunctionAt(to[0]) : null;
			if (callee == null || callee.hasNoReturn()) { count("call-return override kept"); continue; }
			ins.setFlowOverride(FlowOverride.NONE);
			count("call-return override cleared");
			Address fall = ins.getFallThrough();
			if (fall != null && getInstructionAt(fall) == null)
				new DisassembleCommand(new AddressSet(fall), null, true).applyTo(currentProgram, monitor);
		}
		List<Function> fake = new ArrayList<>();
		for (Function f : fm.getFunctions(true)) {
			Address e = f.getEntryPoint();
			Address prev = code.lowerKey(e);
			if (code.containsKey(e) || prev == null || e.subtract(prev) >= 32 || fm.getFunctionAt(prev) == null) continue;
			if (getReferencesTo(e).length == 0) fake.add(f);
			else count("split with references kept");
		}
		for (Function f : fake) {
			fm.removeFunction(f.getEntryPoint());
			count("false function start removed");
		}
		for (Address ad : code.keySet()) {
			Function o = fm.getFunctionAt(ad);
			if (o == null) continue;
			long old = o.getBody().getNumAddresses();
			if (!CreateFunctionCmd.fixupFunctionBody(currentProgram, o, monitor)) count("body refit failed");
			else if (o.getBody().getNumAddresses() > old) count("body grown");
		}
	}

	// Renames a function.
	private void rename(Function f, String name, Address ad) throws Exception {
		try { f.setName(name, SourceType.IMPORTED); }
		catch (ghidra.util.exception.DuplicateNameException x) {
			count("duplicate function name, address appended");
			f.setName(name + "@" + ad, SourceType.IMPORTED);
		}
	}

	// Creates a function with the symbol's name.
	private void create(Address ad, String name) throws Exception {
		CreateFunctionCmd cmd = new CreateFunctionCmd(name, ad, null, SourceType.IMPORTED);
		if (!cmd.applyTo(currentProgram, monitor) || cmd.getFunction() == null) {
			count("function creation failed: label only");
			label(ad, name, true);
		}
	}

	// Sets a label.
	private void label(Address ad, String name, boolean primary) throws Exception {
		SymbolTable st = currentProgram.getSymbolTable();
		for (Symbol s : st.getSymbols(ad)) if (s.getName().equals(name)) return;
		Symbol s = st.createLabel(ad, name, SourceType.IMPORTED);
		if (primary) s.setPrimary();
	}
}
