// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper (own code, independent of the third-party LX loader): re-applies the LE fixup records to the program.
// Why: the oshogbo LX loader 1.7 over-counts the size of every fixup record by 2 bytes (the size field starts at 4,
// which already includes SRCOFF, and adds SRCOFF again), so it stops reading each page's records early and loses
// about 19% of the fixups in ORION2.EXE (absolute data operands stay raw, e.g. [0x000219ec] instead of
// [0x001919ec]). Run it as -preScript, i.e. after import and before auto-analysis.
// It also switches off the "Non-Returning Functions - Discovered" analyzer (see the comment in run()).
// Args: <path to ORION2.EXE> <file offset of the LE header (decimal or 0x..)>
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;

public class ReapplyFixups extends GhidraScript {
	private ByteBuffer buf;

	private long u32(long off) { return buf.getInt((int) off) & 0xffffffffL; }
	private int u16(long off) { return buf.getShort((int) off) & 0xffff; }

	@Override
	protected void run() throws Exception {
		// Watcom code calls its fatal-error helper from many places; with the discovery analyzer on, Ghidra wrongly
		// flags ~150 normal functions as non-returning and cuts the disassembly flow (verified: coverage 50% vs 84%).
		setAnalysisOption(currentProgram, "Non-Returning Functions - Discovered", "false");
		setAnalysisOption(currentProgram, "Decompiler Parameter ID", "false"); // slow, and its noreturn guesses cut flow too
		String[] a = getScriptArgs();
		if (a.length < 2) throw new IllegalArgumentException("args: <exe path> <LE header file offset>");
		byte[] file;
		try (RandomAccessFile f = new RandomAccessFile(a[0], "r")) {
			file = new byte[(int) f.length()];
			f.readFully(file);
		}
		buf = ByteBuffer.wrap(file).order(ByteOrder.LITTLE_ENDIAN);
		long b = Long.decode(a[1]);
		boolean skipCodeTargets = a.length > 2 && a[2].equals("data-only"); // experiment: leave fixups to code targets raw
		if (file[(int) b] != 'L' || file[(int) b + 1] != 'E')
			throw new IllegalStateException("no LE signature at file offset " + b);
		long pages = u32(b + 0x14), pageSize = u32(b + 0x28);
		long objTab = b + u32(b + 0x40), nObj = u32(b + 0x44);
		long fpt = b + u32(b + 0x68), frt = b + u32(b + 0x6c);
		long[] base = new long[(int) nObj], first = new long[(int) nObj], count = new long[(int) nObj], size = new long[(int) nObj];
		for (int i = 0; i < nObj; i++) {
			long e = objTab + 24L * i;
			size[i] = u32(e); base[i] = u32(e + 4); first[i] = u32(e + 12) - 1; count[i] = u32(e + 16);
		}
		int total = 0, changed = 0, skipped = 0;
		for (int o = 0; o < nObj; o++) {
			for (long pg = first[o]; pg < first[o] + count[o] && pg < pages; pg++) {
				long p = frt + u32(fpt + 4 * pg), end = frt + u32(fpt + 4 * (pg + 1));
				long pageBase = base[o] + (pg - first[o]) * pageSize;
				while (p < end) {
					int src = file[(int) p] & 0xff, fl = file[(int) p + 1] & 0xff;
					p += 2;
					boolean list = (src & 0x20) != 0;
					int cnt = 1;
					short so = 0;
					if (list) cnt = file[(int) p++] & 0xff; else { so = buf.getShort((int) p); p += 2; }
					if ((fl & 3) != 0 || (fl & 0x08) != 0) throw new IllegalStateException(
						String.format("unsupported fixup flags 0x%02x at file offset 0x%x", fl, p - 2));
					int obj = (fl & 0x40) != 0 ? u16(p) : (file[(int) p] & 0xff);
					p += (fl & 0x40) != 0 ? 2 : 1;
					long tgt = 0;
					if ((src & 0xf) != 2) { if ((fl & 0x10) != 0) { tgt = u32(p); p += 4; } else { tgt = u16(p); p += 2; } }
					long add = 0;
					if ((fl & 4) != 0) { if ((fl & 0x20) != 0) { add = u32(p); p += 4; } else { add = u16(p); p += 2; } }
					long[] offs = new long[cnt];
					if (list) { for (int i = 0; i < cnt; i++) { offs[i] = buf.getShort((int) p); p += 2; } } else offs[0] = so;
					if ((src & 0xf) != 7) { skipped++; continue; } // only 32-bit offset fixups occur in this file besides selector (2)
					if (skipCodeTargets && obj == 1) { skipped++; continue; }
					long value = base[obj - 1] + tgt + add;
					for (long off : offs) {
						long site = pageBase + off;
						if (site < base[o] || site + 4 > base[o] + size[o]) continue; // page-crossing record, other half handles it
						Address ad = toAddr(site);
						total++;
						if ((currentProgram.getMemory().getInt(ad) & 0xffffffffL) != value) {
							clearListing(ad, ad.add(3));
							currentProgram.getMemory().setInt(ad, (int) value);
							changed++;
						}
					}
				}
			}
		}
		println("REAPPLY fixup sites=" + total + " rewritten=" + changed + " skipped(non-32bit)=" + skipped);
	}
}
