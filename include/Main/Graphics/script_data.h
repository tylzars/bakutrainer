#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// The data of script_data.s in the code area.
// Font records (a range of character codes, its first glyph and the terminator), read by the text routines.
extern const u8 gFont0138[];
extern const u8 gFont0217[];
extern const u8 gFont02f6[];
extern const u8 gFont03d5[];
extern const u8 gFont04b4[];
extern const u8 gFont0593[];
extern const u8 gFont0672[];
extern const u8 gFont0751[];
extern const u8 gFont090f[];
extern const u8 gFont092d[];
extern const u8 gNumberFont0a0c[];
extern const u8 gNumberFont0a1d[];
extern const u8 gNumberFont0a2d[];
extern const u8 gNumberFont0a3e[];
extern const u8 gNumberFont0a71[];
extern const u8 gNumberFont0a82[];
extern const u8 gFont0a91[];
extern const u8 gFont0b70[];

// Model scripts (run by ExecModelScript) and sprite scripts (run by UpdateSprite), by table.
extern const u32 gModelAndSpriteScripts[];
extern const u32 gStageSphereModelScripts[];
extern u32 gStageCameraModelScripts[7];
extern u32 gSceneModelScripts[];
extern void *gSpriteScripts[];

#ifdef __cplusplus
}
#endif
