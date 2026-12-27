# gbawide

EXPAND for Pokemon GBA games: the scene past the 240x160 screen, redrawn from the game's memory after each frame.

- `pk_*` files: copied from PokeDaisy by Lidor Itzhari, <https://gitlab.com/pokedaisy/pokedaisy>, `shared/src/commonMain/cpp/`, commit `821c0380a7da1a4f1906980cf0e2cf7bbd895220` (GPL-3.0, the text is `LICENSE` at the root of this repo).
- Our edits, in `pk_wide.c`, marked `melonadeDS`, for battles in Wishes of Tomorrow: the background is mirrored at the end of its first 256 columns, as the other 256 hold the battle intro's strip, and above and below the screen it is black.
- `NoGameBoy.c`: ours. It answers the calls into PokeDaisy's Game Boy half, which we don't copy.

`../GbaCore.cmake` sets the build definitions: the largest view and three mGBA constants with other names in our mGBA version. `../GbaWideView.cpp` is the only caller. It also adds a game that `pk_wide_games.h` lacks, Wishes of Tomorrow v1.3.1.

To take a newer PokeDaisy version, copy the seven files again, put the edits back and update the commit here.
