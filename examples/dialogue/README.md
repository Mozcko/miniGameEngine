# dialogue

Dialogue demo (#221), zero assets: a gate guard conversation written in the Yarn-style script language
(`mge::DialogueRunner`, ADR 0009) with an English / Spanish string table, drawn with `ui::DialogueBox`.

- **Enter / Space / A** completes the typing, then advances; options with the mouse, arrows / D-pad + Enter / A.
- **L** (or Back) switches the language, even mid-line; **F6 / F9** save and restore the conversation;
  **Enter** restarts at the end, **Esc** quits.
- `<<give_gold -10>>` and `<<mood happy>>` are commands handled by the game (gold counter, guard colour).
- `DIALOGUE_LANG=es` starts in Spanish (a smoke test uses it).
- `DIALOGUE_FILE=path/to/script.yarn` plays that script (starting at `Gate`, else its first node) and reloads it
  live when the file is saved: the current node restarts at its first line, variables are kept (#362).
