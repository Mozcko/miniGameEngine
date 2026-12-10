# 0009. Dialogue: an engine-native runtime for a subset of the Yarn Spinner script language

- Status: Accepted
- Date: 2026-12-10
- Issues: #221

## Context

Narrative games need branching dialogue with variables shared with the game, commands that call game code, save /
restore mid-conversation, and translated lines. #221 asked to integrate an existing format – Ink (inkcpp) or Yarn
Spinner – rather than invent one, and to decide in an ADR. The owner left the choice to the implementation.

## Decision

Use the **Yarn Spinner script syntax** (`.yarn` text: `title:` headers, `---` / `===`, `Speaker: line`, `->` options,
`<<if>>`, `<<set>>`, `<<jump>>`, custom `<<commands>>`, `{expressions}`, `#line:` tags), parsed directly by a small
runtime in `mge_core` (`DialogueProgram`, `DialogueRunner`), instead of linking a third-party runtime.

- Writers use a widely known format and existing editor support (syntax highlighting for `.yarn`).
- No compiler step and no dependency: scripts are parsed at runtime from text, so they also work as zero-asset
  string literals and through `readAssetFile` / asset packs.
- Scripts compile to a flat instruction list per node, so the conversation state is a node name, an index and the
  variables – trivial to save with the rest of the game (ADR 0007).
- `#line:id` tags map lines to the engine's `Localization` string tables, with the script text as the fallback.

## Alternatives considered

- **Ink via inkcpp**: Ink is excellent for heavily branching prose, but it needs the `inklecate` compiler (C#/.NET)
  in the content pipeline, inkcpp's own binary format, and a fetched dependency. Its weave syntax is also harder to
  read for non-writers than Yarn's node/line structure.
- **Official Yarn Spinner**: the reference compiler and runtime are C# (Unity / .NET); there is no maintained C++
  runtime to link, and compiled programs need that compiler.
- **A custom format**: no existing tooling or writer familiarity.

## Consequences

- Only a subset of Yarn is supported (no `<<once>>`, line groups, smart variables, `<<declare>>` types or markup
  attributes). Unsupported syntax is a parse error with a line number, so scripts fail loudly; more features can be
  added to the runtime as games need them.
- Scripts written for the subset are valid Yarn, so they can move to the full Yarn Spinner tooling later.
