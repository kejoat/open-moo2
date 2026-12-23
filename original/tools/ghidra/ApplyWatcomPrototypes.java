// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own script: applies the struct types and the register-convention routine prototypes of the Watcom debug information
// (export written by original/tools/watcomtypes.py) to the open program. Arg: <export.txt> [dry].
// Structs go to the data type category /Watcom; routines get custom storage (register parameters EAX, EDX, EBX, ECX
// or their 16/8-bit parts, return in EAX/AX/AL), source type IMPORTED. Names come from the game: git-ignored local
// projects only. Routines without a Ghidra function at the address are counted and skipped.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.SourceType;
import java.io.*;
import java.util.*;

public class ApplyWatcomPrototypes extends GhidraScript {
	private final Map<String, Structure> structs = new HashMap<>();
	private final Map<String, Integer> n = new TreeMap<>();
	private DataTypeManager dtm;

	private void count(String k) { n.merge(k, 1, Integer::sum); }

	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		if (a.length < 1) throw new IllegalArgumentException("usage: ApplyWatcomPrototypes.java <export.txt> [dry]");
		boolean dry = a.length > 1 && a[1].equalsIgnoreCase("dry");
		List<String[]> rows = new ArrayList<>();
		try (BufferedReader r = new BufferedReader(new FileReader(a[0]))) {
			for (String line; (line = r.readLine()) != null;) if (!line.isEmpty()) rows.add(line.split("\t", -1));
		}
		dtm = currentProgram.getDataTypeManager();
		int tx = dry ? -1 : currentProgram.startTransaction("Apply Watcom prototypes");
		try {
			CategoryPath cat = new CategoryPath("/Watcom");
			for (String[] r : rows) if (r[0].equals("S")) {
				Structure s = new StructureDataType(cat, r[1], Integer.parseInt(r[2]));
				structs.put(r[1], dry ? s : (Structure) dtm.addDataType(s, DataTypeConflictHandler.REPLACE_HANDLER));
				count("struct created");
			}
			for (String[] r : rows) if (r[0].equals("S") && !dry) fillStruct(r);
			for (String[] r : rows) if (r[0].equals("F")) routine(r, dry);
		} finally {
			if (!dry) currentProgram.endTransaction(tx, true);
		}
		for (Map.Entry<String, Integer> e : n.entrySet()) println("PROTO " + e.getKey() + ": " + e.getValue());
	}

	// Fills a struct from its export row.
	private void fillStruct(String[] r) {
		Structure s = structs.get(r[1]);
		for (int i = 3; i + 2 < r.length; i += 3) {
			DataType dt = parse(new int[] { 0 }, r[i + 1]);
			if (dt == null || dt.getLength() <= 0) { count("field type unknown (left undefined)"); continue; }
			int off = Integer.parseInt(r[i]);
			try {
				s.replaceAtOffset(off, dt, dt.getLength(), r[i + 2], null);
				count("field set");
			} catch (Exception x) { count("field not placed (overlap or past the end)"); }
		}
	}

	/** Descriptor grammar: i1 u1 i2 u2 i4 u4 f4 v | p(T) | s:NAME | aN(T) | ? */
	private DataType parse(int[] pos, String d) {
		if (pos[0] >= d.length()) return null;
		char c = d.charAt(pos[0]);
		if (c == 'p' && d.startsWith("p(", pos[0])) {
			pos[0] += 2;
			DataType t = parse(pos, d);
			pos[0]++; // ')'
			return new PointerDataType(t == null ? DataType.DEFAULT : t, 4, dtm);
		}
		if (c == 'a' && pos[0] + 1 < d.length() && Character.isDigit(d.charAt(pos[0] + 1))) {
			int p = d.indexOf('(', pos[0]);
			int cnt = Integer.parseInt(d.substring(pos[0] + 1, p));
			pos[0] = p + 1;
			DataType t = parse(pos, d);
			pos[0]++;
			return t == null || t.getLength() <= 0 ? null : new ArrayDataType(t, cnt, t.getLength());
		}
		if (d.startsWith("s:", pos[0])) { String nm = d.substring(pos[0] + 2); pos[0] = d.length(); return structs.get(nm); }
		if (c == '?') { pos[0]++; return null; }
		String t = d.substring(pos[0], pos[0] + (c == 'v' ? 1 : 2));
		pos[0] += t.length();
		switch (t) {
			case "i1": return SignedByteDataType.dataType;
			case "u1": return ByteDataType.dataType;
			case "i2": return ShortDataType.dataType;
			case "u2": return UnsignedShortDataType.dataType;
			case "i4": return IntegerDataType.dataType;
			case "u4": return UnsignedIntegerDataType.dataType;
			case "f4": return FloatDataType.dataType;
			case "v": return VoidDataType.dataType;
			default: return null;
		}
	}

	// The integer type of the given size.
	private DataType byBytes(int size) {
		switch (size) {
			case 1: return ByteDataType.dataType;
			case 2: return UnsignedShortDataType.dataType;
			default: return UnsignedIntegerDataType.dataType;
		}
	}

	// Sets name, types and register storage of one routine.
	private void routine(String[] r, boolean dry) throws Exception {
		Address ad = toAddr(Long.parseLong(r[1]));
		Function f = currentProgram.getFunctionManager().getFunctionAt(ad);
		if (f == null) { count("routine without a function at the address"); return; }
		if (dry) { count("routine would be applied"); return; }
		try {
			List<Variable> params = new ArrayList<>();
			for (int i = 4, k = 1; i + 1 < r.length; i += 2, k++) {
				Register reg = currentProgram.getRegister(r[i]);
				DataType dt = parse(new int[] { 0 }, r[i + 1]);
				if (dt == null || dt.getLength() != reg.getMinimumByteSize() || dt instanceof VoidDataType) dt = byBytes(reg.getMinimumByteSize());
				params.add(new ParameterImpl("p" + k, dt, new VariableStorage(currentProgram, reg), currentProgram, SourceType.IMPORTED));
			}
			Variable ret;
			if (r[2].isEmpty()) ret = new ReturnParameterImpl(VoidDataType.dataType, currentProgram);
			else {
				Register reg = currentProgram.getRegister(r[2]);
				DataType dt = parse(new int[] { 0 }, r[3]);
				if (dt == null || dt.getLength() != reg.getMinimumByteSize() || dt instanceof VoidDataType) dt = byBytes(reg.getMinimumByteSize());
				ret = new ReturnParameterImpl(dt, new VariableStorage(currentProgram, reg), currentProgram);
			}
			f.updateFunction(null, ret, params, Function.FunctionUpdateType.CUSTOM_STORAGE, true, SourceType.IMPORTED);
			count("prototype applied");
		} catch (Exception x) {
			count("prototype failed: " + x.getClass().getSimpleName());
		}
	}
}
