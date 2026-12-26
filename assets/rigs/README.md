# assets/rigs/

2D characters in the format of DragonBones (#534): `<name>_ske.json` (bones, skins, clips), `<name>_tex.json` and `<name>_tex.png` (its
pictures). `mge::loadRig2D("rigs/fox_ske.json")` reads them.

| Character | Source |
|-----------|--------|
| `fox` | Drawn and animated by `scripts/make-fox-rig.py`: skins `default` and `arctic`; clips `idle`, `run`, `jump`, `fall`, `wave`; events `step` and `hello` |

To change the fox, edit the script and run it (it needs Pillow). Used by `examples/paper_stage` and the tests of the bindings.
