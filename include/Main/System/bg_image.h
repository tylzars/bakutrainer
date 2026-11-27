// Side header of system_init.c: display layers, JPEG decoding, VRAM bank mapping and palette lookup.
#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Result of GetLayerColorCount for a layer in the 15-bit colour mode.
#define LAYER_COLORS_15BIT 0x8000
// Result of GetLayerColorCount for a layer in the palette mode.
#define LAYER_COLORS_PALETTE 0x100
// Display layers: background control values, tile copies and image loading.
u32 GetLayerColorCount(int layer);
int GetLayerWidth(int layer);
int GetLayerRowSize(int layer);
void CopyStripRows(u16 *src, u32 dst, u32 width, u32 stride, u8 *lut);
void CopyStripToLayers(u16 *src, u32 layers, u32 row, u32 width, u32 total, u8 *lut);
void CopyImageToLayer(u8 *src, u32 dst, u32 width, u32 rows);
void LoadImage(int id, int layers);
void LoadImageEx(int id, int layers, int paletteFile, u16 flags);
void LoadImageData(u8 *data, int layers, int paletteFile, u16 flags);

// JPEG decoding: the marker scan, the inverse DCT of one block and the decoder of one image.
u8 *GetNextJpegSegment(void);
void ComputeInverseDctBlock(s16 *in, s16 *quant, u8 *out, u8 *clamp);
void GetJpegSize(u8 *data, u32 *width, u32 *height);
void DecodeJpegToLayers(u8 *data, int layers, void *lut);

void ResetVramBanks(void);
void FreeVramBanks(int type);
void ReallocVramBanks(int type, int size, int addr);
void AllocVramBanks(int type, u32 size, u32 addr);

// Entry of the colour fill queue: a 5-bit colour (three components) and the palette index that reached it.
typedef struct ColorQueueEntry {
    u8 mRed;
    u8 mGreen;
    u8 mBlue;
    u8 mPaletteIndex;
} ColorQueueEntry;

// Nearest-palette lookup: CreateNearestColorTable uploads the 256 colours of file `id` to the palettes of the layers
// in mask `layers`. It returns a 0x8000-byte table that maps a 15-bit colour (r + (g << 5) + (b << 10)) to the nearest
// of those 256 entries. Only LoadImageData calls it, for a nonzero paletteFile. Every LoadImageEx call passes 0, so it
// never runs in this build.
u16 ColorDistanceSquared(u8 (*pal)[3], int red, int green, int blue, int index);
void *CreateNearestColorTable(int id, int layers);

#ifdef __cplusplus
}
#endif
