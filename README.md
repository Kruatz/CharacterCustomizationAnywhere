# Character Customization Anywhere (DAOCustomization)

A [DAOLib](https://github.com/Whocares66-Dev/DAOLib) plugin for Dragon Age: Origins that adds a
"Customize" menu to the inventory, with every head slider of the character creator, a live preview on the
paperdoll, and Apply / Discard.

## Building

Needs Visual Studio with the C++ workload (its bundled vcpkg is used) and a DAOLib source tree.

1. Put DAOLib next to this folder as `..\DAOLib`, or set `DAOLIB_DIR` to its path.
2. Run `build.cmd`. The DLL is written to `build\release\daolib\plugins\DAOCustomization\`.

`tools/gen_ui.py` regenerates `src/EspejoUi.h`, the ActionScript 2 bytecode appended to `inventory.gfx`.
The comments in `src/Main.cpp` are in Spanish. Game addresses are written as in the GOG executable 1.05;
at start-up the plugin looks each function up by its ID in DAOLib's address library, so it runs on the GOG,
Steam and EA app executables, and turns itself off if one is missing. If a function's bytes differ from the
unmodified game (another mod hooked it), it only writes a warning, since it calls those functions and never hooks them.

## License

GPLv3 (see `LICENSE`); third-party notices in `THIRD_PARTY_NOTICES.txt`.
