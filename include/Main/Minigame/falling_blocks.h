#pragma once

#include "types.h"
#include <Main/Scene/stage_data.h>

#ifdef __cplusplus
extern "C" {
#endif

// Sprite object embedded in each piece.
typedef struct Sprite {
    const u16 *mCommand;
    s32 mSpriteId;
    const u16 *mReturnCommand;
    u32 mReturnStates;
    u32 mStates;
    u32 mRequestedStates;
    const u16 *mStateCommands[32];
    u16 mStateKeys[32];
    u16 mStateKey;
    u16 mDuration;
    s16 mElapsed;
    u8 mEnded;
    u8 mSpriteIdHigh;
    u8 mCompareFlags;
    u8 mUnk_e1;
    u16 mRegs[17];
} Sprite;

typedef struct Vec2i {
    s32 x;
    s32 y;
} Vec2i;

// One block on the board (columns 0..5, rows 0..9).
typedef struct Piece {
    u8 mType;
    Sprite mSprite;
    Vec2i mPos;
    // -1: not being removed (SetPieceType). 1: removal started (StartPieceRemoval). UpdateBoard sets 0 once the
    // sprite's mEnded is non-zero. On a pass where its mSpriteId equals gBoard.mMatchSpriteId, UpdateBoard runs
    // RemoveMatchesAt instead of clearing the cell, so 0 does not always mean the cell was cleared.
    s16 mRemovalState;
    u8 mUnk_112[2];
} Piece;

// The falling pair of pieces.
typedef struct Pair {
    Piece mPiece[2];
    Vec2i mPos;
    u8 mDir;
    s32 mSplit;
    // Value of gSystemState.mElapsedFrames when the pair split.
    u32 mSplitFrame;
    s32 mSpeed;
    // -1 until the pair first lands; the pieces are placed when it counts down to 0.
    s16 mLandTimer;
    u8 mLandResetsRemaining;
} Pair;

#define BOARD_COLS 6
#define BOARD_ROWS 10
#define PIECE_LIST_SIZE 60

// Where the second piece of a pair sits from the first (Pair.mDir): above, right, below, left; turning clockwise
// steps through them in this order.
#define PAIR_DIR_UP 0
#define PAIR_DIR_RIGHT 1
#define PAIR_DIR_DOWN 2
#define PAIR_DIR_LEFT 3
// Number of directions a pair turns through.
#define PAIR_DIR_COUNT 4

// Piece type of an empty cell, and of a free entry of the falling-piece list.
#define PIECE_NONE 0
// A piece type below this value is a base type; a type raised by it is the base type's match in PiecesMatch.
#define PIECE_RAISE_OFFSET 7
// Board.mPairState: the matches of the placed pieces are running; the next pair comes once the board is settled.
#define PAIR_STATE_SETTLING 2
// Board.mPairState: the pair is falling.
#define PAIR_STATE_FALLING 0
// Board.mPairState: the pair's pieces were just placed and their matches are not started yet.
#define PAIR_STATE_PLACED 1
// Frames the land timer of a pair counts down from.
#define PAIR_LAND_FRAMES 0x12
// The piece type whose match removes every piece of the base type of the piece under it (see RemoveMatchesAt).
#define PIECE_REMOVER_TYPE 14
typedef struct Board {
    u8 mTableRow;
    u8 mTypeCount;
    u8 mUnk_02[2];
    // The start value of mEndTimer, set with it in SetupFallingBlocks; never read.
    s32 mEndFrameCount;
    u32 mEndTimer;
    s32 mUnk_0c;
    u32 mScore;
    u32 mScoreThreshold;
    u8 mUnk_18;
    u8 mUnk_19[0x194 - 0x19];
    StageInfo mStage;
    u8 mUnk_1ba[0x24c - 0x1ba];
    Piece mGrid[BOARD_COLS][BOARD_ROWS];
    s32 mUnk_42fc;
    s32 mUnk_4300;
    s32 mUnk_4304;
    s32 mUnk_4308;
    u16 mRemovingCount;
    u8 mUnk_430e[0x4310 - 0x430e];
    Piece mList[PIECE_LIST_SIZE];
    u16 mCount;
    Pair mPair;
    Pair mNextPair;
    Sprite mPairMarker;
    u8 mPairState;
    u8 mUnk_8951[3];
    // Cells (x column, y row) where PlacePiece put the pair's first and second piece. Swapped when the pair splits
    // after placing its first piece.
    Vec2i mFirstPieceCell;
    Vec2i mSecondPieceCell;
    s32 mFallSpeed;
    s16 mRaisedGapRemaining;
    u16 mRaisedGapMin;
    u16 mRaisedGapLimit;
    s16 mRemoverGapRemaining;
    u16 mRemoverGapMin;
    u16 mRemoverGapLimit;
    s32 mMatchSpriteId;
    // Per piece type (index type - 1), set by SetupFallingBlocks. The types before type mTypeCount get a random share
    // of a random total, that type gets the rest, and the types after it get -1. StartPieceRemoval lowers it by 1
    // (not below 0) for types below 7. Nothing else reads it in this build.
    s32 mTypeRemovalsRemaining[6];
    s32 mPieceScore;
    s32 mRemovedCount;
} Board;

int GetFallingBlocksValue(int tableRow, int column);
void CellToBoardPos(s8 col, s8 row, Vec2i *out);
void BoardPosToCell(const Vec2i *pos, s8 *col, s8 *row);
u16 PickRaisedGap(void);
void DecrementRaisedGapAndRaiseType(u8 *type);
u16 PickRemoverGap(void);
void DecrementRemoverGapAndSetRemover(u8 *type);
u8 PickPieceType(u8 lo, u8 hi);
void SetPieceType(Piece *piece, u8 type);
void DrawPiece(Piece *piece, int screenX, int screenY, int layer, int isSecondPiece);
void PlacePiece(const Piece *src, u8 col, u8 row, int unused, Vec2i *out);
void StartPieceRemoval(Piece *piece);
BOOL DropPiece(Piece *piece);
void ResetLandTimer(Pair *pair);
void SwapPairPieces(Pair *pair);
void GetPairSecondPos(const Pair *pair, Vec2i *out);
void LandPair(Pair *pair, Piece *unused);
void MovePairLeft(Pair *pair);
void MovePairRight(Pair *pair);
void TurnPairTo(Pair *pair, u8 dir);
void TurnPairClockwise(Pair *pair);
void TurnPairCounterclockwise(Pair *pair);
void PickNextPair(void);
void TakeNextPair(void);
void DrawPair(Pair *pair, int pairKind, int showMarker);
BOOL DropPair(Pair *pair);
void DropPairUntilLanded(Pair *pair);
BOOL IsBoardSettled(void);
void AddFallingPiece(const Piece *src);
BOOL IsCellEmpty(u8 col, u8 row);
void ClearCell(u8 col, u8 row);
void FillStartingBoard(u8 level);
void RemovePiecesOfType(u8 type);
void StartPieceFall(u8 col, u8 row);
BOOL PiecesMatch(u8 col, u8 row, u8 col2, u8 row2);
void RemoveMatchesAt(u8 col, u8 row);
void RemoveAllMatches(void);
void StartAllPieceFalls(void);

// The board, the falling pairs and the round's counters.
extern Board gBoard;

void DrawBoard(void);
void UpdateBoard(void);
void EndFallingBlocks(int unused);
void SetupFallingBlocks(void);
void DrawFallingBlocks(void);
void UpdateFallingBlocks(void);
void LeaveFallingBlocks(void);
int GetFallingBlocksScoreThreshold(u8 tableRow);

#ifdef __cplusplus
}
#endif
