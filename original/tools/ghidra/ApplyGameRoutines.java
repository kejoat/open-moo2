// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own script: gives the game routines listed in game-routines.json our own names and register-convention prototypes
// (Watcom: parameters in EAX, EDX, EBX, ECX in that order, result in EAX). Own names and own parameter names only.
// Args: <game-routines.json>. Routine addresses are code addresses and identical in 1.31 and 1.40b23.
// Entry fields: address, name, params [{reg, name, type}], returns ("void" or a type), note (kept as plain comment).
// Types: int, uint, short, ushort, byte, char, ptr (pointer to undefined), void.
import com.google.gson.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.SourceType;
import java.io.*;
import java.util.*;

public class ApplyGameRoutines extends GhidraScript {
	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		if (a.length < 1) throw new IllegalArgumentException("usage: ApplyGameRoutines.java <game-routines.json>");
		JsonObject root;
		try (Reader r = new FileReader(a[0])) { root = JsonParser.parseReader(r).getAsJsonObject(); }
		int ok = 0, missing = 0, failed = 0;
		int tx = currentProgram.startTransaction("Apply game routines");
		try {
			for (JsonElement e : root.getAsJsonArray("routines")) {
				JsonObject o = e.getAsJsonObject();
				Address ad = toAddr(Long.decode(o.get("address").getAsString()));
				Function f = currentProgram.getFunctionManager().getFunctionAt(ad);
				if (f == null) { missing++; continue; }
				try {
					List<Variable> params = new ArrayList<>();
					for (JsonElement pe : o.getAsJsonArray("params")) {
						JsonObject p = pe.getAsJsonObject();
						Register reg = currentProgram.getRegister(p.get("reg").getAsString());
						DataType dt = type(p.get("type").getAsString());
						params.add(new ParameterImpl(p.get("name").getAsString(), dt, new VariableStorage(currentProgram, reg), currentProgram, SourceType.USER_DEFINED));
					}
					String rt = o.get("returns").getAsString();
					Variable ret = rt.equals("void") ? new ReturnParameterImpl(VoidDataType.dataType, currentProgram)
						: new ReturnParameterImpl(type(rt), new VariableStorage(currentProgram, currentProgram.getRegister(rt.equals("short") || rt.equals("ushort") ? "AX" : rt.equals("byte") || rt.equals("char") ? "AL" : "EAX")), currentProgram);
					f.updateFunction(null, ret, params, Function.FunctionUpdateType.CUSTOM_STORAGE, true, SourceType.USER_DEFINED);
					f.setName(o.get("name").getAsString(), SourceType.USER_DEFINED);
					if (o.has("note")) f.setComment(o.get("note").getAsString());
					ok++;
				} catch (Exception x) {
					failed++;
					println("GAMEROUTINES failed " + ad + ": " + x);
				}
			}
		} finally {
			currentProgram.endTransaction(tx, true);
		}
		println("GAMEROUTINES applied=" + ok + " no_function=" + missing + " failed=" + failed);
	}

	// The data type for a type name of the JSON file.
	private DataType type(String t) {
		switch (t) {
			case "int": return IntegerDataType.dataType;
			case "uint": return UnsignedIntegerDataType.dataType;
			case "short": return ShortDataType.dataType;
			case "ushort": return UnsignedShortDataType.dataType;
			case "byte": return ByteDataType.dataType;
			case "char": return CharDataType.dataType;
			case "ptr": return new PointerDataType(DataType.DEFAULT, 4, currentProgram.getDataTypeManager());
			default: throw new IllegalArgumentException("unknown type " + t);
		}
	}
}
