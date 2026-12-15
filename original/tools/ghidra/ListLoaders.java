// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own helper: prints the loaders Ghidra's class searcher found (checks that the LX extension is active).
import ghidra.app.script.GhidraScript;
import ghidra.app.util.opinion.Loader;
import ghidra.util.classfinder.ClassSearcher;

public class ListLoaders extends GhidraScript {
	@Override
	protected void run() throws Exception {
		for (Class<? extends Loader> c : ClassSearcher.getClasses(Loader.class)) {
			println("LOADER " + c.getName());
		}
		try {
			Class<?> k = Class.forName("lx.LXLoader");
			println("DIRECT " + k + " cl=" + k.getClassLoader());
			println("DIRECT instance " + k.getDeclaredConstructor().newInstance());
		} catch (Throwable t) {
			println("DIRECT failed: " + t);
		}
	}
}
