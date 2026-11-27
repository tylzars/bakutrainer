#pragma once

#include "types.h"
#include <nitro/fx.h>
#include <Main/Scene/move_object.h>
#include <Main/System/game_util.h>

#ifdef __cplusplus
extern "C" {
#endif

// One 16-byte record of the stage data file's position chunk.
typedef struct MapEntry {
    u16 mKey;
    // Flags. GetMapEntryAngle reads this byte as an angle (<< 8).
    u8 mAngleHigh;
    u8 mGroup;
    // The position: three 32-bit values split into halfwords.
    u16 mX[2];
    u16 mY[2];
    u16 mZ[2];
} MapEntry;

#define MAP_RECORDS 20

// One object of a stage's object list (4 + 2 * n bytes).
typedef struct MapObjDef {
    // Its entry in chunk 0x5513.
    u16 mEntryIndex;
    // Plus CameraState.mModelFileBase: the id of the model the placed object shows.
    u8 mModelFile;
    // n, the number of halfwords that follow.
    u8 mActionCount;
    u16 mActions[1];
} MapObjDef;

// The state of one placed object (0x190 bytes). Its Model (0x178 bytes) starts at 4 and runs to 0x17c, so the
// members from mAnimId to the bits at 0x176 are fields of that Model reached through the record.
typedef struct MapRecord {
    MapObjDef *mDef;
    u8 mModel[0x150 - 4];
    // Model.mFirstAnim.mId: the id of its animation 0.
    u16 mAnimId;
    // That animation's mPlayFrames.
    u16 mAnimPlayFrames;
    u8 mUnk_154[0x174 - 0x154];
    // The Model's mId: the model file.
    u16 mModelFile;
    // Model.mFlagBits.
    u16 mUnk_176_0 : 4;
    u16 mHideParts : 1;
    u16 mUnk_176_5 : 2;
    u16 mUnk_176_7 : 1;
    u16 mUnk_176_8 : 1;
    u16 mReachedStep : 1;
    u16 mAnimEnded : 1;
    u16 mStepTexAnim : 1;
    u16 mStopAnim : 1;
    u16 mUnk_176_13 : 3;
    u8 mUnk_178[4];
    Vec3 mPos;
    u16 mAngle;
    u8 mHidden;
    u8 mSkipped;
    u8 mAlpha;
    u8 mUnk_18d[3];
} MapRecord;

// An entry of the sorted table at MapState.mPairs: a key and the value it maps to. AllocMapPairs allocates the table,
// but nothing in this build fills it (mPairCount stays 0), so FindMapPairValueOrKey always returns its key.
typedef struct MapPair {
    u16 mKey;
    u16 mValue;
} MapPair;

// One cell (4 bytes) of the grid at MapState.mCells. The grid covers the area of chunk 0x5530 that holds the point
// WalkMapArea starts from, and has fewer than 10000 cells.
typedef struct MapCell {
    // A direction to the target.
    s8 mFromTargetX;
    s8 mFromTargetZ;
    s8 mSide;
    // How the cell was reached; 0 = not visited.
    u8 mReachKind;
} MapCell;

// An entry of the table at MapState.mMarkers. WalkMapArea adds one for an area cell that names an object,
// CollectMapCellBlocks for a visible cell block.
typedef struct MapMarker {
    // The model file DrawMap draws: mMarkerFileBase - 1 + key. Bit 15 is set when ClassifyMapRectLodCode added a
    // MAP_LOD code to the key; DrawMap masks it off for the draw, but compares the whole value in its mMarkerFilter
    // test.
    u16 mModelFile;
    u16 mUnk_02;
    s32 mX;
    s32 mZ;
} MapMarker;

// A point of a ring of the stage data file's chunk 0x5540 as ReadMapRings unpacks it: x and z, a bottom and a top
// height (mTopY 0 when the ring has none).
typedef struct MapRingPoint {
    s32 x;
    s32 z;
    s16 mBottomY;
    s16 mTopY;
} MapRingPoint;

// An object drawn with a model: the model and its draw parameters.
typedef struct CameraTarget {
    Model mModel;
    DrawParams mDraw;
} CameraTarget;

// An animation track of the camera: a base position, a timestamp at 0xc, the model id, frame and frame
// count, and flags.
typedef struct CameraTrack {
    Vec3 mOrigin;
    u32 mLastFrame;
    u16 mAnimId;
    u16 mPlayFrames;
    u16 mFramesPerAnimFrame;
    u8 mEnded : 1;
    u8 mUsesClock : 1;
    u8 mLoops : 1;
    u8 mJumpOnce : 1;
    u8 mJumpAlways : 1;
    u8 mHeld : 1;
    u8 mUnk_16_6 : 2;
} CameraTrack;

// The camera's block at 0x9c. The camera code passes its address to UpdateAndDrawModel; the scene code keeps a
// pointer to it and moves the two camera positions at 0x204 and 0x228.
typedef struct CameraMotion {
    Model mModel;
    DrawParams mDraw;
    CameraTrack mPosTrack;
    CameraTrack mLookAtTrack;
    CameraTrack mPosLookAtTrack;
    Vec3 mPosBlendPoint;
    u8 mUnk_210[0x21c - 0x210];
    Vec3 mPosBlendStart;
    Vec3 mLookAtBlendPoint;
    Vec3 mLookAtBlendStart;
} CameraMotion;

// Values of mViewKind (CameraView), the view set up last. Code that needs a view sets it up again when another one
// is current.
// SetupCameraView's perspective view from the camera. 0 is also the field's start value.
#define VIEW_KIND_CAMERA 0
// SetupOrthoModelView's orthographic view of the sprite space shifted left by 6, for models drawn in modes 4 and up.
#define VIEW_KIND_ORTHO_MODEL 1
// SetupOrthoSpriteView's orthographic view of the 0x100 x 0xc0 sprite space, for DrawSpritePolygons.
#define VIEW_KIND_ORTHO_SPRITE 2
// Set by ReleaseGxPool: none of the three is current, so the next set-up of any of them runs.
#define VIEW_KIND_NONE 0xff

// Camera view settings at 0x2dc of the camera: blend counters, field of view, follow targets, modes and fog.
typedef struct CameraView {
    Vec3 mLookAtBlendEnd;
    u8 mLookAtFrames;
    u8 mLookAtFrameCount;
    u8 mPosFrames;
    u8 mPosFrameCount;
    u8 mFieldOfViewFrames;
    u8 mUnk_11[3];
    u16 mFieldOfViewAngle;
    u16 mFieldOfViewStart;
    u16 mFieldOfViewGoal;
    u8 mUnk_1a[2];
    // The objects position modes 0 and 4 (mPosTarget) and look-at modes 5 and 6 (mLookAtTarget) follow. Nothing
    // writes them in this build, and those modes are never set.
    CameraTarget *mPosTarget;
    CameraTarget *mLookAtTarget;
    s32 mLookAtOffsetY;
    s32 mPosTargetDistance;
    s32 mPosTargetOffsetY;
    u16 mLookAtRestartDist;
    // UpdateCamera's position mode; only 1 is stored in this build.
    u8 mPosMode;
    // UpdateCamera's look-at mode; only 8 is stored in this build.
    u8 mLookAtMode;
    u8 mUnk_34[0x38 - 0x34];
    s32 mFogDepth;
    s32 mFogSpan;
    u16 mFogColor;
    u8 mUnk_42[2];
    s32 mViewDistance;
    u8 mUnk_48[2];
    // The view set up last (VIEW_KIND_*).
    u8 mViewKind;
    // The polygon alpha and id the sprite polygon code last wrote to the polygon attribute register. DrawSpritePolygons
    // writes the register again (with mPolygonId) only when its alpha differs from mPolygonAlpha.
    u8 mPolygonAlpha;
    u8 mPolygonId;
    u8 mPosEaseDivisor;
    u8 mLookAtEaseDivisor;
    u8 mUnk_4f;
    u16 *mCellRecOffsets;
    u16 mDrawLimit;
    u16 mHeading;
    u8 mUnk_58[0x5a - 0x58];
    u8 mMarkerAnimOff;
    // The lights that are on, one bit per light number. No writer keeps earlier bits (SetLight0 stores 1,
    // ClearLightMask 0, SetLight clears it before setting bit `num`), so it holds 0 or a single bit.
    u8 mLightMask;
    u8 mSkipObjects;
    u8 mUnk_5d[3];
    s32 mObjectsDrawn;
    const u16 *mFogTable;
} CameraView;

// The camera (0x344 bytes at 0x2024 of the map object gMapState). The ARM camera and model code reaches its bytes
// through gMapState + 0x2000 (0x2310 and 0x234a), and its halfwords through gMapState + 0x2300 (0x2314..0x2318 and
// 0x2340..0x2356).
typedef struct CameraState {
    u16 mModelFileBase;
    u16 mAnimIdBase;
    void (*mActionCallback)();
    // DrawMap's table of object lists to place: 32 pointers, allocated for the call and freed after use.
    // CollectMapCellBlocks adds the list of each visible cell block with no bound check on the 32 slots.
    u8 **mObjLists;
    u8 mObjListCount;
    u8 mUnk_0d[3];
    // The nearest ring segment FindNearestRingSegment last found: its ring, its two ends, the nearest point and the
    // ring's key. A call that finds none leaves them as they were.
    u16 *mNearestRing;
    MapRingPoint mNearestSegmentStart;
    MapRingPoint mNearestSegmentEnd;
    MapRingPoint mNearestPoint;
    // The squared distance of the nearest point (a u32 in units of 512, stored in a u16); nothing reads it.
    u16 mNearestDistSq;
    u16 mNearestRingKey;
    u8 mLastPolyGroup;
    u8 mLastPolyKey;
    u8 mUnk_3e[2];
    u32 mCellSize;
    u32 mActionMask;
    u16 *mMapData;
    u16 *mSeenMapData;
    u16 mMapFile;
    // A model DrawMap draws at the camera position when not 0 (SetupMap's cameraModelFile). Every SetupMap call in this
    // build passes 0.
    u16 mCameraModelFile;
    u16 mCellCountX;
    u16 mCellCountZ;
    // The model file of marker key 1 (SetupMap's markerFileBase): a marker's file is mMarkerFileBase - 1 + key.
    u16 mMarkerFileBase;
    u8 mStartCellKind;
    u8 mMarkersBright : 1;
    u8 mUnk_5b_1 : 1;
    u8 mEmptyCellFound : 1;
    u8 mAreaWalk : 1;
    u8 mHasBlock : 1;
    u8 mUnk_5b_5 : 3;
    Vec3 mPos;
    s32 mUpX;
    s32 mUpY;
    s32 mUpZ;
    Vec3 mLookAt;
    Vec3 mPosGoal;
    Vec3 mLookAtGoal;
    u8 mEaseShift;
    u8 mUnk_99[3];
    CameraMotion mMotion;
    CameraView mView;
} CameraState;

// The map object (0x2368 bytes of .bss, up to gScriptWork). MapState.mBlockMarks and MapState.mAreaMarks are bit sets,
// indexed by cell number
// and by position in a rectangle. It also holds the squared distance limits and the pair table's search step.
// mViewDerivedMtx is computed from mViewMtx and has its translation at 0x90; mProjectionMtx is the projection.
// Matching: every file reaches the camera as part of this object. The compiler then counts each camera access as
// lying past the declared end (pool anchor offset plus member offset exceeds the object's size), which keeps those
// loads and stores in the original order against other stores.
typedef struct MapState {
    s32 mLimitViewDistance;
    u32 mLodLimitsSq[3];
    u8 mLodScale;
    u8 mUnk_11[3];
    u16 mPairCount;
    u16 mPairStep;
    u16 mPairAllocCount;
    u8 mUnk_1a[2];
    MapPair *mPairs;
    u8 mPairsSorted;
    u8 mPairsOff;
    u8 mUnk_22[2];
    u32 *mBlockMarks;
    u32 *mAreaMarks;
    MapMarker *mMarkers;
    MapCell *mCells;
    u16 mBlockMarksSize;
    u16 mMarkerCount;
    // With bit 15 set, DrawMap draws only the markers whose file is the low bits + mMarkerFileBase. Only 0 is stored
    // in this build.
    u16 mMarkerFilter;
    u8 mUnk_3a[2];
    MtxFx43 mViewMtx;
    MtxFx43 mViewDerivedMtx;
    MtxFx44 mProjectionMtx;
    s32 mEmptyCellX;
    s32 mEmptyCellZ;
    MapRecord mRecords[MAP_RECORDS];
    CameraState mCamera;
} MapState;

// Chunk keys of the stage data file (GetMapChunk). Chunk 0x5514 (stage_camera.c) and the floor chunks (map_floor.h)
// are read elsewhere.
#define MAP_CHUNK_CELLS 0x5510 // the cell table
#define MAP_CHUNK_CELL_REC_OFFSETS 0x5511 // offsets of the cell block records
#define MAP_CHUNK_CELL_RECS 0x5512 // the cell block records (MapCellRec)
#define MAP_CHUNK_ENTRIES 0x5513 // MapEntry
#define MAP_CHUNK_POLYS 0x5516 // MapPoly
#define MAP_CHUNK_POLY_VERTS 0x5517 // the polygons' vertex index lists
#define MAP_CHUNK_AREAS 0x5530 // MapArea
#define MAP_CHUNK_RINGS 0x5540 // the ring quadtree (MapRingLeaf)

// The chunk of the stage data file whose key is id; 0 when the file has no such chunk.
u16 *GetMapChunk(u32 id);

// FindNearestRingSegment's result. With MAP_RING_HIT the low bits hold the segment's ring << 8 | segment.
#define MAP_RING_HIT 0x80000000 // a segment was found
#define MAP_RING_SEVERAL 0x40000000 // more than one segment in range
#define MAP_RING_AT_END 0x20000000 // a nearest point was a segment end
#define MAP_RING_TIE 0x10000000 // another segment was as near as the nearest

u32 FindNearestRingSegment(Vec3 *pos, int radius, int top, int bottom, u16 any, u16 none);
void *GetFirstLinkedRing(void *ringNode);
int SetLinkedRingKeys(u16 *entry, u16 mask, u16 bits);
BOOL IsBoxInView(Vec3 *pos, int scaleX, int scaleY, int scaleZ);
BOOL IsMapCellMarkedInViewDistance(s32 x, s32 z);
s32 GetMapEntryX(MapEntry *entry);
s32 GetMapEntryY(MapEntry *entry);
s32 GetMapEntryZ(MapEntry *entry);
u16 GetMapEntryAngle(MapEntry *entry);
void GetMapEntryPosById(u32 id, Vec3 *out);
void GetMapEntryPosByIndex(u32 index, Vec3 *pos, u8 *flags);
MapEntry *GetMapEntry(u32 entryId, u8 *count);
BOOL IsPosInMapPoly(int group, int key, Vec3 *pos);

// Defined further on in this file.
// The cell table of chunk 0x5510: per map cell, the number of its cell block record (low 15 bits, 0 = none) and a
// flag in bit 15. Stops the program when the chunk is missing.
u16 *GetMapCellChunk(void);
// The vertex index list of one polygon of chunk 0x5516; *count receives its vertex count, or 0 when the walk passes
// group. NULL with *count unwritten when no polygon matches.
u16 *FindMapPolyVerts(int group, int key, u32 *count);
// Stores up to `max` polygon keys matching (group, key) in out; returns how many.
u32 FindMapPolys(int group, int key, u16 *out, u32 max);
// Allocates the table of count pairs and clears its fill count.
void AllocMapPairs(u16 count);
// The squared distance, in units of 512, from the camera's map position to the rectangle at (x, z) of
// cellCountX by cellCountZ cells; 0 when the position lies inside.
u32 GetCameraRectDistSq(int x, int z, int cellCountX, int cellCountZ);
// Classifies how far the rectangle is from the camera: the low bits of flags plus a limit class.
u32 ClassifyMapRectLodCode(u32 flags, int x, int z, int cellCountX, int cellCountZ);
// Maps key through the sorted pair table (sorting it first when needed); key itself when it has no entry.
u32 FindMapPairValueOrKey(u32 key);
void SetupMap(u16 mapFile, u16 cameraModelFile, u16 markerFileBase, u16 pairAllocCount, u16 modelFileBase,
              u16 animIdBase);
void ResetMap(u16 mapFile, u16 cameraModelFile, u16 markerFileBase, u16 count);
// Frees the map buffers and clears the records.
void ReleaseMap(void);
// Clears the 20 records of gMapState (and CameraState.mModelFileBase/mAnimIdBase when resetBases is 1).
void ClearMapRecords(int resetBases);
// Runs the actions of one placed object's definition and starts the animation they pick.
void RunMapRecordActions(MapRecord *rec);
// Places (or finds) the object of each definition of a list and draws it.
void PlaceAndDrawMapObjList(u8 *objs);
// Marks the grid cell next to (fromX, fromZ) on the way to (targetX, targetZ); FALSE when no cell on the way is marked.
BOOL TrySetMapCellReach(int fromX, int fromZ, int stride, int targetX, int targetZ);
// Collects the visible cells around the grid cell of (px, pz).
void WalkMapArea(u32 posX, u32 posZ);
// Collects the cell blocks of chunk 0x5512 in view of the camera, starting from the cell under (x, z).
void CollectMapCellBlocks(int x, int z);
// Moves the camera position and look-at point a step towards mPosGoal and mLookAtGoal and sets up the projection.
void EaseCameraToGoals(void);
// The camera's field of view angle.
u16 GetCameraFieldOfViewAngle(void);
// Sets up the projection with the far distance scaled by 8 when scaleViewDistance is 1.
void SetupCameraViewEx(int scaleViewDistance);
// Sets up the projection and view matrices from the camera, after resetting the geometry engine and raising
// mPos.y by 0xc800 when the position equals the look-at point.
void SetupCameraView(void);
// Rebuilds the visible cells, objects and markers for a camera at (x, z) and draws the markers.
void DrawMap(s32 x, s32 z);
// Turns the view angle towards the look-at point.
void UpdateCameraHeading(void);
// One step of the view angle blend.
void UpdateCameraFieldOfView(void);
// Moves the look-at point towards pos.
void UpdateCameraLookAt(Vec3 *pos);
// Moves the camera position towards pos.
void UpdateCameraPosAndFieldOfView(Vec3 *pos);
// Starts the view angle blend towards degrees.
void StartFieldOfViewBlend(int degrees);
// Sets the point the position or look-at blend moves towards.
void SetupCameraBlend(int mode, int entryId, int frameCount);
void AdvanceCameraTrack(CameraTrack *track, s32 *whole, s32 *next, s32 *rest);
// Moves the camera by its position and look-at modes, then sets up the view.
void UpdateCamera(void);
// Sets the fog with the default density table.
void SetFog(int fogDepth, int fogSpan, int fogColor);
// Sets the fog (off when fogDepth and fogSpan are 0), its colour and the clear colour, and loads a density table.
void SetFogEx(int fogDepth, int fogSpan, int fogColor, const u16 *table);
// Sets light 0's colour and a -z direction and marks it on.
void SetLight0(int r, int g, int b, int z);
void ClearLightMask(void);

#ifdef __cplusplus
}
#endif
