// Hardware registers the game code reads and writes, by their register names (one address each).
#pragma once

#include "types.h"
#include <nitro/cp.h>

#define reg_GX_VCOUNT (*(vu16 *) 0x04000006)
#define reg_G2_BG3PA (*(vu16 *) 0x04000030)
#define reg_G2_BG3PB (*(vu16 *) 0x04000032)
#define reg_G2_BG3PC (*(vu16 *) 0x04000034)
#define reg_G2_BG3PD (*(vu16 *) 0x04000036)
#define reg_G2_BG3X (*(vu32 *) 0x04000038)
#define reg_G2_BG3Y (*(vu32 *) 0x0400003c)
#define reg_G2_BLDCNT (*(vu16 *) 0x04000050)
#define reg_G2_BLDALPHA (*(vu16 *) 0x04000052)
#define reg_GX_MASTER_BRIGHT (*(vu16 *) 0x0400006c)
#define reg_G3_MTX_RESTORE (*(vu32 *) 0x04000450)
#define reg_G3_LIGHT_VECTOR (*(vu32 *) 0x040004c8)
#define reg_G3_SWAP_BUFFERS (*(vu32 *) 0x04000540)
#define reg_G2S_DB_BG3CNT (*(vu16 *) 0x0400100e)
#define reg_G2S_DB_BG3PA (*(vu16 *) 0x04001030)
#define reg_G2S_DB_BG3PB (*(vu16 *) 0x04001032)
#define reg_G2S_DB_BG3PC (*(vu16 *) 0x04001034)
#define reg_G2S_DB_BG3PD (*(vu16 *) 0x04001036)
#define reg_G2S_DB_BG3X (*(vu32 *) 0x04001038)
#define reg_G2S_DB_BG3Y (*(vu32 *) 0x0400103c)
#define reg_G2S_DB_BLDCNT (*(vu16 *) 0x04001050)
#define reg_G2S_DB_BLDALPHA (*(vu16 *) 0x04001052)
#define reg_GXS_DB_MASTER_BRIGHT (*(vu16 *) 0x0400106c)
