#pragma once

#include "types.h"
#include <Main/Graphics/text_draw.h>

#ifdef __cplusplus
extern "C" {
#endif

// The fonts, the model scripts and the sprite scripts that the text, model and sprite routines read, in the code area
// between the stage map menu and the start-up code.

// A font record read by the text routines: one range of character codes and the list terminator, a range whose first
// and last code are 0.
typedef struct Font {
    FontRange mRange;
    u16 mEndFirst;
    u16 mEndLast;
} Font; /* a */

// The fonts: the text routines take the address of one (DrawText, AddTextObjSlot, DrawButtonEx) or a list of addresses
// (DrawTextEx). A terminator's glyph is read from the next 2 bytes, the next record's first code.
extern Font gFonts[22];

// The script tables, followed by the sprite scripts and the two model scripts after them: the tables hold the
// addresses of model scripts (run by ExecModelScript) and of sprite scripts (run by UpdateSprite).
typedef struct ScriptTables {
    /* 000 */ u32 mModelAndSpriteScripts[41];  // 39 model scripts, then 2 sprite scripts (indices 39 and 40)
    /* 0a4 */ u32 mStageSphereModelScripts[39];
    /* 140 */ u32 mStageCameraModelScripts[7];
    /* 15c */ u32 mSceneModelScripts[12];
    /* 18c */ void *mSpriteScripts[39];
    /* 228 */ u16 mSpriteScript_ac88[13];
    /* 242 */ u16 mSpriteScript_aca2[12];
    /* 25a */ u16 mSpriteScript_acba[21];
    /* 284 */ u16 mSpriteScript_ace4[21];
    /* 2ae */ u16 mSpriteScript_ad0e[21];
    /* 2d8 */ u16 mSpriteScript_ad38[21];
    /* 302 */ u16 mSpriteScript_ad62[4];
    /* 30a */ u16 mModelScript_ad6a[30];
    /* 346 */ u16 mModelScript_ada6[35];
} ScriptTables; /* 38c */

extern ScriptTables gScriptTables;

// The zero fill after the fonts, then the model and sprite scripts that come before the script tables.
typedef struct ScriptsBeforeTables {
    u8 mFill[28];
    u16 mModelScript_a700[7];
    u16 mModelScript_a70e[18];
    u16 mModelScript_a732[18];
    u16 mModelScript_a756[18];
    u16 mModelScript_a77a[18];
    u16 mModelScript_a79e[18];
    u16 mModelScript_a7c2[18];
    u16 mSpriteScript_a7e6[8];
    u16 mModelScript_a7f6[2];
    u16 mModelScript_a7fa[7];
    u16 mSpriteScript_a808[16];
    u16 mSpriteScript_a828[22];
    u16 mSpriteScript_a854[10];
    u16 mSpriteScript_a868[16];
    u16 mSpriteScript_a888[16];
    u16 mSpriteScript_a8a8[12];
    u16 mSpriteScript_a8c0[12];
    u16 mModelScript_a8d8[7];
    u16 mModelScript_a8e6[7];
    u16 mModelScript_a8f4[8];
    u16 mSpriteScript_a904[12];
    u16 mSpriteScript_a91c[12];
    u16 mSpriteScript_a934[12];
    u16 mSpriteScript_a94c[12];
    u16 mSpriteScript_a964[12];
    u16 mSpriteScript_a97c[12];
    u16 mSpriteScript_a994[10];
    u16 mSpriteScript_a9a8[10];
    u16 mSpriteScript_a9bc[10];
    u16 mSpriteScript_a9d0[10];
    u16 mSpriteScript_a9e4[10];
    u16 mSpriteScript_a9f8[10];
    u16 mSpriteScript_aa0c[10];
    u16 mSpriteScript_aa20[32];
} ScriptsBeforeTables; /* 37c */

// The scripts after the script tables: 38 model scripts and the one they jump into, 38 short ones and the one they
// jump into, then the rest of the model and sprite scripts.
typedef struct ScriptsAfterTables {
    u16 mModelScript_adec[14];
    u16 mModelScript_ae08[15];
    u16 mModelScript_ae26[15];
    u16 mModelScript_ae44[16];
    u16 mModelScript_ae64[15];
    u16 mModelScript_ae82[15];
    u16 mModelScript_aea0[15];
    u16 mModelScript_aebe[15];
    u16 mModelScript_aedc[16];
    u16 mModelScript_aefc[15];
    u16 mModelScript_af1a[15];
    u16 mModelScript_af38[15];
    u16 mModelScript_af56[15];
    u16 mModelScript_af74[15];
    u16 mModelScript_af92[16];
    u16 mModelScript_afb2[16];
    u16 mModelScript_afd2[16];
    u16 mModelScript_aff2[15];
    u16 mModelScript_b010[16];
    u16 mModelScript_b030[15];
    u16 mModelScript_b04e[16];
    u16 mModelScript_b06e[15];
    u16 mModelScript_b08c[15];
    u16 mModelScript_b0aa[15];
    u16 mModelScript_b0c8[15];
    u16 mModelScript_b0e6[15];
    u16 mModelScript_b104[16];
    u16 mModelScript_b124[15];
    u16 mModelScript_b142[15];
    u16 mModelScript_b160[15];
    u16 mModelScript_b17e[15];
    u16 mModelScript_b19c[16];
    u16 mModelScript_b1bc[15];
    u16 mModelScript_b1da[15];
    u16 mModelScript_b1f8[15];
    u16 mModelScript_b216[15];
    u16 mModelScript_b234[15];
    u16 mModelScript_b252[15];
    u16 mModelScript_b270[106];
    u16 mModelScript_b344[6];
    u16 mModelScript_b350[6];
    u16 mModelScript_b35c[6];
    u16 mModelScript_b368[6];
    u16 mModelScript_b374[6];
    u16 mModelScript_b380[6];
    u16 mModelScript_b38c[6];
    u16 mModelScript_b398[6];
    u16 mModelScript_b3a4[6];
    u16 mModelScript_b3b0[6];
    u16 mModelScript_b3bc[6];
    u16 mModelScript_b3c8[6];
    u16 mModelScript_b3d4[6];
    u16 mModelScript_b3e0[6];
    u16 mModelScript_b3ec[6];
    u16 mModelScript_b3f8[6];
    u16 mModelScript_b404[6];
    u16 mModelScript_b410[6];
    u16 mModelScript_b41c[6];
    u16 mModelScript_b428[6];
    u16 mModelScript_b434[6];
    u16 mModelScript_b440[6];
    u16 mModelScript_b44c[6];
    u16 mModelScript_b458[6];
    u16 mModelScript_b464[6];
    u16 mModelScript_b470[6];
    u16 mModelScript_b47c[6];
    u16 mModelScript_b488[6];
    u16 mModelScript_b494[6];
    u16 mModelScript_b4a0[6];
    u16 mModelScript_b4ac[6];
    u16 mModelScript_b4b8[6];
    u16 mModelScript_b4c4[6];
    u16 mModelScript_b4d0[6];
    u16 mModelScript_b4dc[6];
    u16 mModelScript_b4e8[6];
    u16 mModelScript_b4f4[6];
    u16 mModelScript_b500[6];
    u16 mModelScript_b50c[79];
    u16 mModelScript_b5aa[18];
    u16 mModelScript_b5ce[31];
    u16 mModelScript_b60c[31];
    u16 mModelScript_b64a[25];
    u16 mModelScript_b67c[7];
    u16 mSpriteScript_b68a[14];
    u16 mSpriteScript_b6a6[19];
    u16 mSpriteScript_b6cc[12];
    u16 mSpriteScript_b6e4[23];
    u16 mSpriteScript_b712[13];
    u16 mSpriteScript_b72c[13];
    u16 mSpriteScript_b746[13];
    u16 mSpriteScript_b760[13];
    u16 mSpriteScript_b77a[13];
    u16 mSpriteScript_b794[13];
    u16 mSpriteScript_b7ae[18];
    u16 mSpriteScript_b7d2[7];
} ScriptsAfterTables; /* 9f4 */

extern ScriptsBeforeTables gScriptsBeforeTables;
extern ScriptsAfterTables gScriptsAfterTables;

// Names of the fonts and of the tables inside gFonts and gScriptTables, by which the code that reads them refers to
// them (the linker script defines them).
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
