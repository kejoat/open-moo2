# Decisions (ADRs)

One file per decision: `NNNN-short-topic.md` (four digits, counting from `0001`). Style as in the a4 project:

```markdown
# NNNN: Title

- Date: YYYY-MM-DD
- Status: proposed | accepted (owner) | superseded by NNNN

## Context / the decision / reasons / consequences
```

Short, in own words, with the reasons. A changed decision gets a new ADR that supersedes the old one; the old file
stays with its status updated.

| ADR | Topic | Status |
|---|---|---|
| [0001](0001-reference-edition-and-import-sources.md) | Reference edition 1.31; versions the import must support; community changes only as options | accepted (owner) |
| [0002](0002-license-agpl-dual.md) | License AGPL-3.0-only + commercial licenses, simple CLA | accepted (owner) |
