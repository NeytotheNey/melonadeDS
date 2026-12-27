# gbawide

EXPAND for Pokemon GBA games: the scene past the 240x160 screen, redrawn from the game's memory after each frame.

- `pk_*` files: copied unedited from PokeDaisy by Lidor Itzhari, <https://gitlab.com/pokedaisy/pokedaisy>, `shared/src/commonMain/cpp/`, commit `821c0380a7da1a4f1906980cf0e2cf7bbd895220` (GPL-3.0, the text is `LICENSE` at the root of this repo).
- `NoGameBoy.c`: ours. It answers the calls into PokeDaisy's Game Boy half, which we don't copy.

`../GbaCore.cmake` sets the build definitions: the largest view and three mGBA constants with other names in our mGBA version. `../GbaWideView.cpp` is the only caller.

To take a newer PokeDaisy version, copy the seven files again and update the commit here.
