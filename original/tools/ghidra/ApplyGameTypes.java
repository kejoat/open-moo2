// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own script: creates our own struct types of the game tables (colony_rec, planet_rec, star_rec, player_rec, ship_rec)
// from the layout description game-types.json (written by gen_game_types.py from the verified save layout) and gives
// the pointer globals of the tables the type "<struct> *". Own names only; no game data.
// Args: <game-types.json> [data-shift]   data-shift = 0x8000 for 1.40b23 (its data addresses are 1.31 + 0x8000), 0 for 1.31.
import com.google.gson.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.symbol.SourceType;
import java.io.*;
import java.util.*;

public class ApplyGameTypes extends GhidraScript {
	private final Map<String, Integer> n = new TreeMap<>();

	private void count(String k) { n.merge(k, 1, Integer::sum); }

	@Override
	protected void run() throws Exception {
		String[] a = getScriptArgs();
		if (a.length < 1) throw new IllegalArgumentException("usage: ApplyGameTypes.java <game-types.json> [data-shift]");
		long shift = a.length > 1 ? Long.decode(a[1]) : 0;
		JsonObject root;
		try (Reader r = new FileReader(a[0])) { root = JsonParser.parseReader(r).getAsJsonObject(); }
		DataTypeManager dtm = currentProgram.getDataTypeManager();
		CategoryPath cat = new CategoryPath("/OpenMOO2");
		Map<String, Structure> structs = new HashMap<>();
		int tx = currentProgram.startTransaction("Apply game types");
		try {
			for (JsonElement te : root.getAsJsonArray("types")) {
				JsonObject t = te.getAsJsonObject();
				Structure s = new StructureDataType(cat, t.get("name").getAsString(), t.get("size").getAsInt());
				for (JsonElement fe : t.getAsJsonArray("fields")) {
					JsonObject f = fe.getAsJsonObject();
					int size = f.get("size").getAsInt(), cnt = f.get("count").getAsInt(), off = f.get("offset").getAsInt();
					String kind = f.get("kind").getAsString();
					DataType base = scalar(kind, size);
					DataType dt = cnt > 1 ? new ArrayDataType(base, cnt, base.getLength()) : base;
					if (kind.equals("s")) dt = new ArrayDataType(CharDataType.dataType, size, 1);
					if (kind.equals("h")) dt = new ArrayDataType(ByteDataType.dataType, size, 1);
					s.replaceAtOffset(off, dt, dt.getLength(), f.get("name").getAsString(), null);
					count("field");
				}
				structs.put(s.getName(), (Structure) dtm.addDataType(s, DataTypeConflictHandler.REPLACE_HANDLER));
				count("struct");
			}
			for (JsonElement ge : root.getAsJsonArray("globals")) {
				JsonObject g = ge.getAsJsonObject();
				Structure s = structs.get(g.get("type").getAsString());
				Address ad = toAddr(g.get("address").getAsLong() + shift);
				DataType dt = g.get("pointer").getAsBoolean() ? new PointerDataType(s, 4, dtm) : s;
				clearListing(ad, ad.add(dt.getLength() - 1));
				createData(ad, dt);
				String nm = g.get("name").getAsString();
				if (currentProgram.getSymbolTable().getGlobalSymbol(nm, ad) == null)
					currentProgram.getSymbolTable().createLabel(ad, nm, SourceType.USER_DEFINED);
				count("global typed");
			}
		} finally {
			currentProgram.endTransaction(tx, true);
		}
		for (Map.Entry<String, Integer> e : n.entrySet()) println("GAMETYPES " + e.getKey() + ": " + e.getValue());
	}

	// The Ghidra type for a kind and size of the layout.
	private DataType scalar(String kind, int size) {
		boolean signed = kind.equals("i");
		switch (size) {
			case 1: return signed ? SignedByteDataType.dataType : ByteDataType.dataType;
			case 2: return signed ? ShortDataType.dataType : UnsignedShortDataType.dataType;
			case 4: return signed ? IntegerDataType.dataType : UnsignedIntegerDataType.dataType;
			default: return ByteDataType.dataType; // text fields: replaced by a char array by the caller
		}
	}
}
