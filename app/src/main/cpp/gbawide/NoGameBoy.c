// The Game Boy half of pk_wide.c's calls, answered as "not a Game Boy game", since our mGBA is built without Game Boy.
#include "pk_wide.h"

int pk_wide_gb_knows(uint32_t crc) { (void) crc; return 0; }
int pk_wide_gb_configure(uint32_t crc) { (void) crc; return 0; }
void pk_wide_gb_reset(void) {}
void pk_wide_gb_snap(void) {}
int pk_wide_gb_scene(void) { return 0; }
int pk_wide_gb_in_battle(void) { return 0; }
int pk_wide_gb_in_menu(void) { return 0; }
int pk_wide_gb_wants_close(void) { return 0; }
int pk_wide_gb_last_mode(void) { return 0; }
int pk_wide_gb_last_score(void) { return 0; }
int pk_wide_gb_last_torn(void) { return 0; }
int pk_battle_menu_gb_hidden(void) { return 0; }
int pk_battle_menu_gb_sign_why(void) { return 0; }

int pk_wide_gb_view(struct mCore* core, const uint32_t* frame, uint32_t* out, struct PkWideView view, uint32_t* centre)
{
    (void) core; (void) frame; (void) out; (void) view; (void) centre;
    return 0;
}

int pk_wide_gb_glow(struct mCore* core, const uint32_t* frame, uint32_t* out, struct PkWideView view)
{
    (void) core; (void) frame; (void) out; (void) view;
    return 0;
}

void pk_battle_menu_gb_hide(struct mCore* core, int mode, uint32_t battleMode) { (void) core; (void) mode; (void) battleMode; }
