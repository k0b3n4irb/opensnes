/* Assets whose names start with a digit, used from C (test_digit_asset.py). */
#include <snes.h>
#include <snes/anim.h>

#include "res/1hero_meta.inc"
#include "res/1hero_anim.h"
#include "res/walker_anim.h"
#include "res/1hero.inc"

u16 r_bytes;    /* length of the tiles */
u16 r_color;    /* first two bytes of colour 1 of the palette */
u16 r_item;     /* tile of the second item of the first metasprite */
u16 r_clips;    /* the two clip tables are there */
u16 done;

int main(void) {
    consoleInit();
    dmaCopyVram(asset_1hero_tiles, 0x0000, (u16)(asset_1hero_tiles_end - asset_1hero_tiles));
    r_bytes = (u16)(asset_1hero_tiles_end - asset_1hero_tiles);
    r_color = (u16)(asset_1hero_pal[2] | (asset_1hero_pal[3] << 8));
    r_item = asset_1hero_metasprites[0][1].tile;
    r_clips = (u16)((asset_1hero_anims[0] != 0) + (walker_anims[0] != 0));
    done = 0xBEEF;
    setScreenOn();
    while (1) {
        WaitForVBlank();
    }
    return 0;
}
