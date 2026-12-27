# openmoo2-tool campaign

For authors who write a single-player campaign by hand ([`../campaign-start-guide.md`](../campaign-start-guide.md), the format:
[`../design/campaign.md`](../design/campaign.md)). It needs no game data. Implementation: `src/cli/src/campaign_commands.cpp` on the document of the
campaign editor (`src/editor`, #1498).

## `campaign format`

Writes `campaign.json` and the files of texts tidily. **What they say stays the same:** every value, the order, notes, and parts that this version of the
program does not know.

```
usage: openmoo2-tool [--json] campaign format FILE [--check]
```

```
openmoo2-tool campaign format my-campaign                         # the folder, or its campaign.json
openmoo2-tool campaign format my-campaign --check                 # writes nothing; ends with 1 when a file is not tidy
openmoo2-tool --json campaign format my-campaign
```

- **The layout:** two spaces, a list or an object in one line when it has at most 120 letters, the outermost one never; UTF-8; the lines end as they did in the file, on Windows or elsewhere. Letters like
  `ä` stand as they are, signs nobody can see (a hard blank, a mark of width zero) as `\u00a0`. A second time changes nothing, so it suits a campaign kept in Git.
- **The files of your campaign are changed in place,** which is the purpose of the command. Each new file is written beside the old one and takes its place in one step, and only when it reads the
  same as before; so a full disk or a power cut costs nothing. No copy is left behind.
- **What the game finds wrong is told** with file, line and station, in the lines of the files as they are afterwards. Mistakes inside a campaign do not keep the command
  from its work, and its exit code is 0 all the same.
- **Not touched** is a folder with a file that is no JSON (the message names the line), one that holds no campaign, a campaign of a newer major format, a file that is a link, and one that
  grows beyond 1 MiB, more than the game reads.

With `--json`, `data` is:

```json
{"campaign": "my-campaign", "files": ["campaign.json", "text/en.json"], "changed": ["campaign.json"],
 "problems": [{"warning": false, "file": "campaign.json", "line": 31, "station": "first",
               "place": "campaign.json: nodes[0].places[0].star", "text": "..."}]}
```

Error codes: `file-not-found`, `bad-campaign`, `not-tidy` (only with `--check`), `io`.
