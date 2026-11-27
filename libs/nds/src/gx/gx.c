#include <nitro/gx.h>

// Nonzero while the displays are on.
u16 data_020644a0 = 1;
// Display mode that GX_DispOn restores.
u16 gSavedDispMode;

#define GX_DISPCNT_KEEP_MASK 0xfff0fff0 // everything except the display mode and BG mode

u16 GX_VBlankIntr(BOOL enable) {
    u16 previous = reg_GX_DISPSTAT & GX_DISPSTAT_VBLANK_IRQ;
    if (enable) {
        reg_GX_DISPSTAT |= GX_DISPSTAT_VBLANK_IRQ;
    } else {
        reg_GX_DISPSTAT &= ~GX_DISPSTAT_VBLANK_IRQ;
    }
    return previous;
}

// Switches the displays off, remembering the display mode for GX_DispOn.
void GX_DispOff(void) {
    u32 cnt = reg_GX_DISPCNT;
    data_020644a0 = 0;
    gSavedDispMode = (cnt & GX_DISPCNT_MODE_MASK) >> GX_DISPCNT_MODE_SHIFT;
    reg_GX_DISPCNT = cnt & ~GX_DISPCNT_MODE_MASK;
}

void GX_DispOn(void) {
    u16 mode;
    data_020644a0 = 1;
    mode = gSavedDispMode;
    if (mode != 0) {
        reg_GX_DISPCNT = (reg_GX_DISPCNT & ~GX_DISPCNT_MODE_MASK) | (mode << GX_DISPCNT_MODE_SHIFT);
        return;
    }
    reg_GX_DISPCNT |= GX_DISPCNT_MODE_GRAPHICS << GX_DISPCNT_MODE_SHIFT;
}

void GX_SetGraphicsMode(u32 dispMode, u32 bgMode, u32 bg0As) {
    u16 isDispOn = data_020644a0;
    u32 cur = reg_GX_DISPCNT;
    gSavedDispMode = (u16) dispMode;
    if (isDispOn == 0) {
        dispMode = 0;
    }
    reg_GX_DISPCNT = (cur & GX_DISPCNT_KEEP_MASK) | (dispMode << GX_DISPCNT_MODE_SHIFT) | bgMode | (bg0As << 3);
    if (gSavedDispMode == 0) {
        data_020644a0 = 0;
    }
}
