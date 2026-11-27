#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/System/game_util.h>
#include <Main/Scene/move_object.h>
#include <Main/System/sound_control.h>
#include <Main/Minigame/falling_blocks.h>
#include <Main/Scene/mode_select.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Graphics/script_data.h>
#include <Main/System/state_flow.h>
#include <Main/System/system_init.h>
#include <Main/Graphics/gx_pool.h>
#include <nitro/os.h>
#include <stdio.h>

Board gBoard;

// Value in column `column` of row `tableRow` of the mode's table file.
int GetFallingBlocksValue(int tableRow, int column) {
    return GetFileValue(0xd66, column + tableRow * 12);
}

// Converts a board cell to its position, with 8 fractional bits.
void CellToBoardPos(s8 col, s8 row, Vec2i *out) {
    out->x = (col * 20 + 0x4d) << 8;
    out->y = (row * 20 - 4) << 8;
}

// Converts a position with 8 fractional bits to its board cell.
void BoardPosToCell(const Vec2i *pos, s8 *col, s8 *row) {
    *col = ((pos->x >> 8) - 0x4d) / 20;
    *row = ((pos->y >> 8) + 4) / 20;
}

// Picks how many picked pieces pass before the next raised type; 0 once in ten times.
u16 PickRaisedGap(void) {
    return (NextRandom() % 10 == 0) ? 0 : RandomRange(gBoard.mRaisedGapMin, gBoard.mRaisedGapLimit);
}

// Counts one picked piece down; at 0 or below raises the type by 7 and picks the next gap.
void DecrementRaisedGapAndRaiseType(u8 *type) {
    gBoard.mRaisedGapRemaining--;
    if (gBoard.mRaisedGapRemaining <= 0) {
        *type += 7;
        gBoard.mRaisedGapRemaining = PickRaisedGap();
    }
}

// Picks how many picked pieces pass before the next remover type.
u16 PickRemoverGap(void) {
    return RandomRange(gBoard.mRemoverGapMin, gBoard.mRemoverGapLimit);
}

// Counts one picked piece down; at 0 or below makes the type the remover type and picks the next gap.
void DecrementRemoverGapAndSetRemover(u8 *type) {
    gBoard.mRemoverGapRemaining--;
    if (gBoard.mRemoverGapRemaining <= 0) {
        *type = 0xe;
        gBoard.mRemoverGapRemaining = PickRemoverGap();
    }
}

// Picks a type from lo to hi by a roll of 1..100: one type per step of 100 / (hi - lo + 1), lo first; hi gets the rest.
u8 PickPieceType(u8 lo, u8 hi) {
    int roll = RandomRange(1, 100);
    int span = hi - lo;
    int step = 100 / (span + 1);
    int i;
    int sum = 0;

    for (i = 0; i < span; i++) {
        sum += step;
        if (roll < sum) {
            break;
        }
    }
    return lo + i;
}

// Sets the piece's type, cancels a removal marker (mRemovalState = -1) and, for a type other than 0, starts the type's
// sprite.
void SetPieceType(Piece *piece, u8 type) {
    piece->mType = type;
    piece->mRemovalState = -1;
    if (type != 0) {
        u32 idx;

        if (type < 7) {
            idx = type + 12;
        } else {
            idx = type + 11;
        }
        StartSprite(&piece->mSprite, gSpriteScripts[(u16) idx]);
    }
}

void DrawPiece(Piece *piece, int screenX, int screenY, int layer, int flag) {
    int prio;
    int frame;

    if (piece->mType != 0) {
        if (layer == 1) {
            prio = 0x1ff;
        } else {
            prio = 0xff;
        }
        if (piece->mRemovalState >= 0) {
            prio -= 5;
        }
        frame = UpdateSprite(&piece->mSprite);
        if (layer == 2) {
            frame++;
            if (flag == 0) {
                prio--;
            }
        }
        DrawSpriteReturnOne(frame, screenX, screenY, prio, -1, layer);
    }
}

// Copies the piece into the cell and stores the cell in *out. In row 0 the piece in column 2 ends the round; in the
// other columns it is cleared again at once.
void PlacePiece(const Piece *src, u8 col, u8 row, int unused, Vec2i *out) {
    gBoard.mGrid[col][row] = *src;
    CellToBoardPos(col, row, &gBoard.mGrid[col][row].mPos);
    if (out != NULL) {
        out->x = col;
        out->y = row;
    }
    if (row == 0) {
        if (col == 2) {
            EndFallingBlocks(1);
        } else {
            ClearCell(col, row);
        }
    }
}

void StartPieceRemoval(Piece *piece) {
    if (piece->mRemovalState < 0 && piece->mType != 0) {
        gBoard.mRemovingCount++;
        piece->mRemovalState = 1;
        piece->mSprite.mRequestedStates |= 1;
        if (piece->mType < 7) {
            s32 left = gBoard.mTypeRemovalsRemaining[piece->mType - 1] - 1;

            if (left < 0) {
                left = 0;
            }
            gBoard.mTypeRemovalsRemaining[piece->mType - 1] = left;
        }
        PlayWaveKeepAlive(0x56, 0x4b, 0, 0x40, 0xffff, 0);
        if (piece->mType < 7) {
            AddCappedAt999Shifted(&gBoard.mScore, gBoard.mPieceScore, 0);
        }
        gBoard.mRemovedCount++;
    }
}

BOOL DropPiece(Piece *piece) {
    s8 cell[2];

    piece->mPos.y += 0x640;
    BoardPosToCell(&piece->mPos, &cell[1], &cell[0]);
    if (cell[0] + 1 >= BOARD_ROWS || !IsCellEmpty(cell[1], cell[0] + 1)) {
        PlacePiece(piece, cell[1], cell[0], 0, NULL);
        return TRUE;
    }
    return FALSE;
}

// Restarts the land timer when it is running (above 0) and resets remain, using one.
void ResetLandTimer(Pair *pair) {
    if (pair->mLandTimer > 0 && pair->mLandResetsRemaining != 0) {
        pair->mLandTimer = 0x12;
        pair->mLandResetsRemaining--;
    }
}

void SwapPairPieces(Pair *pair) {
    Piece tmp = pair->mPiece[0];

    pair->mPiece[0] = pair->mPiece[1];
    pair->mPiece[1] = tmp;
}

void GetPairSecondPos(const Pair *pair, Vec2i *out) {
    *out = pair->mPos;
    switch (pair->mDir) {
        case PAIR_DIR_UP:
            out->y -= 5 << 10;
            break;
        case PAIR_DIR_RIGHT:
            out->x += 5 << 10;
            break;
        case PAIR_DIR_DOWN:
            out->y += 5 << 10;
            break;
        case PAIR_DIR_LEFT:
            out->x -= 5 << 10;
            break;
    }
}

void LandPair(Pair *pair, Piece *unused) {
    s8 cell[2];

    if (pair->mLandTimer < 0) {
        pair->mLandTimer = 0x12;
        PlayWaveKeepAlive(0x57, 0x4b, 0, 0x40, 0xffff, 0);
    }
    BoardPosToCell(&pair->mPos, &cell[1], &cell[0]);
    CellToBoardPos(cell[1], cell[0], &pair->mPos);
}

void MovePairLeft(Pair *pair) {
    Vec2i pos;
    s8 cell[2];

    if (pair->mSplit == 0) {
        if (pair->mDir == PAIR_DIR_LEFT) {
            GetPairSecondPos(pair, &pos);
        } else {
            pos = pair->mPos;
        }
        BoardPosToCell(&pos, &cell[1], &cell[0]);
        if (pair->mDir == PAIR_DIR_DOWN) {
            cell[0]++;
        }
        if (cell[1] > 0 && IsCellEmpty(cell[1] - 1, cell[0])) {
            BOOL free;

            if (cell[0] >= BOARD_ROWS) {
                free = TRUE;
            } else {
                free = IsCellEmpty(cell[1] - 1, cell[0] + 1);
            }
            if (free) {
                pair->mPos.x -= 5 << 10;
                ResetLandTimer(pair);
            }
        }
        PlayWaveKeepAlive(0x10c, 0x4b, 0, 0x40, 0xffff, 0);
    }
}

void MovePairRight(Pair *pair) {
    Vec2i pos;
    s8 cell[2];

    if (pair->mSplit == 0) {
        if (pair->mDir == PAIR_DIR_RIGHT) {
            GetPairSecondPos(pair, &pos);
        } else {
            pos = pair->mPos;
        }
        BoardPosToCell(&pos, &cell[1], &cell[0]);
        if (pair->mDir == PAIR_DIR_DOWN) {
            cell[0]++;
        }
        if (cell[1] < BOARD_COLS - 1 && IsCellEmpty(cell[1] + 1, cell[0])) {
            BOOL free;

            BOOL edge = cell[0] >= BOARD_ROWS || cell[0] <= 0;

            if (edge) {
                free = TRUE;
            } else {
                free = IsCellEmpty(cell[1] + 1, cell[0] + 1);
            }
            if (free) {
                pair->mPos.x += 5 << 10;
                ResetLandTimer(pair);
            }
        }
        PlayWaveKeepAlive(0x10c, 0x4b, 0, 0x40, 0xffff, 0);
    }
}

void TurnPairTo(Pair *pair, u8 dir) {
    s8 cell[2];
    s8 row;
    s8 row1;
    s8 row2;

    BoardPosToCell(&pair->mPos, &cell[1], &cell[0]);
    row = cell[0];
    row1 = row < BOARD_ROWS - 1 ? row + 1 : row;
    row2 = row1 < BOARD_ROWS - 1 ? row1 + 1 : row1;
    switch (dir) {
        case PAIR_DIR_UP:
            pair->mDir = dir;
            ResetLandTimer(pair);
            return;
        case PAIR_DIR_RIGHT:
            if (cell[1] < BOARD_COLS - 1 && IsCellEmpty(cell[1] + 1, row) && IsCellEmpty(cell[1] + 1, row1)) {
                pair->mDir = dir;
                return;
            }
            if (cell[1] > 0 && IsCellEmpty(cell[1] - 1, cell[0]) && IsCellEmpty(cell[1] - 1, row1)) {
                pair->mDir = dir;
                pair->mPos.x -= 5 << 10;
                ResetLandTimer(pair);
                return;
            }
            SwapPairPieces(pair);
            ResetLandTimer(pair);
            return;
        case PAIR_DIR_DOWN:
            if (row < BOARD_ROWS - 1 && IsCellEmpty(cell[1], row1) && IsCellEmpty(cell[1], row2)) {
                pair->mDir = dir;
                ResetLandTimer(pair);
                return;
            }
            pair->mDir = dir;
            pair->mPos.y -= 5 << 10;
            ResetLandTimer(pair);
            return;
        case PAIR_DIR_LEFT:
            if (cell[1] > 0 && IsCellEmpty(cell[1] - 1, cell[0]) && IsCellEmpty(cell[1] - 1, row1)) {
                pair->mDir = dir;
                ResetLandTimer(pair);
                return;
            }
            if (cell[1] < BOARD_COLS - 1 && IsCellEmpty(cell[1] + 1, cell[0]) && IsCellEmpty(cell[1] + 1, row1)) {
                pair->mDir = dir;
                pair->mPos.x += 5 << 10;
                ResetLandTimer(pair);
                return;
            }
            SwapPairPieces(pair);
            ResetLandTimer(pair);
            return;
    }
}

void TurnPairClockwise(Pair *pair) {
    if (pair->mSplit == 0) {
        TurnPairTo(pair, (pair->mDir + 1) % 4);
        PlayWaveKeepAlive(0x17b, 0x4b, 0, 0x40, 0xffff, 0);
    }
}

void TurnPairCounterclockwise(Pair *pair) {
    if (pair->mSplit == 0) {
        int dir;

        if (pair->mDir == PAIR_DIR_UP) {
            dir = PAIR_DIR_LEFT;
        } else {
            dir = (pair->mDir - 1) % 4;
        }
        TurnPairTo(pair, dir);
        PlayWaveKeepAlive(0x17b, 0x4b, 0, 0x40, 0xffff, 0);
    }
}

// Fills the next pair with two picked types, upright, at the start position.
void PickNextPair(void) {
    Pair *pair = &gBoard.mNextPair;
    u8 type[2];

    type[1] = PickPieceType(1, gBoard.mTypeCount);
    DecrementRaisedGapAndRaiseType(&type[1]);
    DecrementRemoverGapAndSetRemover(&type[1]);
    type[0] = PickPieceType(1, gBoard.mTypeCount);
    DecrementRaisedGapAndRaiseType(&type[0]);
    DecrementRemoverGapAndSetRemover(&type[0]);
    SetPieceType(&pair->mPiece[0], type[1]);
    SetPieceType(&pair->mPiece[1], type[0]);
    pair->mDir = PAIR_DIR_UP;
    pair->mSplit = FALSE;
    pair->mSpeed = gBoard.mFallSpeed;
    pair->mLandTimer = -1;
    pair->mLandResetsRemaining = 3;
    pair->mPos.x = 0x37 << 10;
    pair->mPos.y = 0x45 << 8;
}

// Makes the next pair the current one, picks a new next pair and puts the current one above column 2.
void TakeNextPair(void) {
    gBoard.mPair = gBoard.mNextPair;
    PickNextPair();
    CellToBoardPos(2, 0, &gBoard.mPair.mPos);
    gBoard.mPair.mPos.y -= 5 << 10;
    gBoard.mPairState = 0;
}

// Draws the pair's pieces and, when showMarker is set, the pair marker over the first piece.
void DrawPair(Pair *pair, int pairKind, int showMarker) {
    Vec2i pos;

    if (pairKind == 2 || gBoard.mPairState < 2) {
        DrawPiece(&pair->mPiece[0], pair->mPos.x >> 8, pair->mPos.y >> 8, 1, 0);
        if (pair->mSplit == 0) {
            GetPairSecondPos(pair, &pos);
            DrawPiece(&pair->mPiece[1], pos.x >> 8, pos.y >> 8, 1, 1);
            if (showMarker != 0) {
                UpdateSprite(&gBoard.mPairMarker);
                DrawSpriteReturnOne(gBoard.mPairMarker.mSpriteId, pair->mPos.x >> 8, pair->mPos.y >> 8, 0xfa, -1, 1);
            }
        }
    }
}

// Lowers the pair and places its pieces when they land; returns TRUE once it has landed or while the board is busy.
BOOL DropPair(Pair *pair) {
    BOOL result = FALSE;
    s32 speed;
    Vec2i partner;
    Vec2i swap;
    s8 cell[4];

    if (gBoard.mPairState != 0 || gBoard.mRemovingCount != 0 || gBoard.mCount != 0) {
        return TRUE;
    }
    if (pair->mSplit != 0) {
        speed = 0x19 << 12;
    } else {
        speed = pair->mSpeed;
    }
    pair->mPos.y += (speed << 4) / 1024;
    GetPairSecondPos(pair, &partner);
    pair->mPiece[0].mPos = pair->mPos;
    pair->mPiece[1].mPos = partner;
    BoardPosToCell(&pair->mPos, &cell[3], &cell[2]);
    BoardPosToCell(&partner, &cell[1], &cell[0]);
    if (cell[2] < 0 || cell[0] < 0) {
        return FALSE;
    }
    if (cell[2] == BOARD_ROWS || cell[0] == BOARD_ROWS) {
        cell[2]--;
        cell[0]--;
    }
    if (pair->mLandTimer > 0) {
        pair->mLandTimer--;
    }
    if (cell[2] + 1 >= BOARD_ROWS || (pair->mSplit == 0 && cell[0] + 1 >= BOARD_ROWS)) {
        result = TRUE;
        if (pair->mLandTimer == 0) {
            PlacePiece(&pair->mPiece[0], cell[3], cell[2], 1, &gBoard.mFirstPieceCell);
            if (pair->mSplit == 0) {
                PlacePiece(&pair->mPiece[1], cell[1], cell[0], 1, &gBoard.mSecondPieceCell);
            } else {
                PlayWaveKeepAlive(0x57, 0x4b, 0, 0x40, 0xffff, 0);
            }
            gBoard.mPairState = 1;
            return TRUE;
        }
        LandPair(pair, (pair->mSplit != 0 || cell[2] + 1 >= BOARD_ROWS) ? &pair->mPiece[0] : &pair->mPiece[1]);
    }
    if (pair->mSplit == 0 && !IsCellEmpty(cell[1], cell[0] + 1)) {
        result = TRUE;
        if (pair->mLandTimer == 0) {
            PlacePiece(&pair->mPiece[1], cell[1], cell[0], 1, &gBoard.mSecondPieceCell);
            if (pair->mDir == PAIR_DIR_LEFT || pair->mDir == PAIR_DIR_RIGHT) {
                pair->mSplit = TRUE;
                pair->mSplitFrame = gSystemState.mElapsedFrames;
                pair->mLandTimer = 0;
            } else {
                PlacePiece(&pair->mPiece[0], cell[3], cell[2], 1, &gBoard.mFirstPieceCell);
                gBoard.mPairState = result;
                return result;
            }
        } else {
            LandPair(pair, &pair->mPiece[1]);
        }
    }
    if (!IsCellEmpty(cell[3], cell[2] + 1)) {
        result = TRUE;
        if (pair->mLandTimer == 0) {
            PlacePiece(&pair->mPiece[0], cell[3], cell[2], 1, &gBoard.mFirstPieceCell);
            if (pair->mSplit == 0) {
                if (pair->mDir == PAIR_DIR_LEFT || pair->mDir == PAIR_DIR_RIGHT) {
                    pair->mSplit = TRUE;
                    pair->mSplitFrame = gSystemState.mElapsedFrames;
                    pair->mLandTimer = 0;
                    pair->mPiece[0] = pair->mPiece[1];
                    pair->mPos = partner;
                    swap = gBoard.mFirstPieceCell;
                    gBoard.mFirstPieceCell = gBoard.mSecondPieceCell;
                    gBoard.mSecondPieceCell = swap;
                } else {
                    PlacePiece(&pair->mPiece[1], cell[1], cell[0], 1, &gBoard.mSecondPieceCell);
                    gBoard.mPairState = result;
                    return result;
                }
            } else {
                gBoard.mPairState = result;
                if (gSystemState.mElapsedFrames - pair->mSplitFrame > 1) {
                    PlayWaveKeepAlive(0x57, 0x4b, 0, 0x40, 0xffff, 0);
                }
                return TRUE;
            }
        } else {
            LandPair(pair, pair->mPiece);
        }
    }
    return result;
}

void DropPairUntilLanded(Pair *pair) {
    do {
    } while (!DropPair(pair));
}

BOOL IsBoardSettled(void) {
    if (gBoard.mRemovingCount == 0 && gBoard.mCount == 0) {
        return TRUE;
    }
    return FALSE;
}

void AddFallingPiece(const Piece *src) {
    int i;

    for (i = 0; i < PIECE_LIST_SIZE; i++) {
        if (gBoard.mList[i].mType == 0) {
            gBoard.mList[i] = *src;
            gBoard.mCount++;
            return;
        }
    }
}

BOOL IsCellEmpty(u8 col, u8 row) {
    if (gBoard.mGrid[col][row].mType == 0) {
        return TRUE;
    }
    return FALSE;
}

void ClearCell(u8 col, u8 row) {
    gBoard.mGrid[col][row].mType = 0;
}

// Starting contents of the board for each level, rows top to bottom, columns left to right.
const u8 gStartingBoards[2][BOARD_ROWS][BOARD_COLS] = {
    {
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {1, 2, 1, 1, 1, 3},
    },
    {
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 2, 2, 0, 0},
        {2, 2, 2, 2, 2, 2},
    },
};

void FillStartingBoard(int level) {
    int col;
    int row;

    for (col = 0; col < BOARD_COLS; col++) {
        for (row = 0; row < BOARD_ROWS; row++) {
            SetPieceType(&gBoard.mGrid[col][row], gStartingBoards[level][row][col]);
            CellToBoardPos(col, row, &gBoard.mGrid[col][row].mPos);
        }
    }
}

void RemovePiecesOfType(u8 type) {
    int col;
    int row;

    for (col = 0; col < BOARD_COLS; col++) {
        for (row = 0; row < BOARD_ROWS; row++) {
            if (type == gBoard.mGrid[col][row].mType) {
                StartPieceRemoval(&gBoard.mGrid[col][row]);
            }
        }
    }
}

void StartPieceFall(u8 col, u8 row) {
    Piece *column = gBoard.mGrid[col];

    if (column[row].mType != 0 && row < BOARD_ROWS - 1 && column[row + 1].mType == 0) {
        AddFallingPiece(&column[row]);
        ClearCell(col, row);
    }
}

BOOL PiecesMatch(u8 col, u8 row, u8 col2, u8 row2) {
    Piece *piece = &gBoard.mGrid[col][row];
    Piece *neighbor = &gBoard.mGrid[col2][row2];

    if (piece->mType == 0 || neighbor->mType == 0) {
        return FALSE;
    }
    if (piece->mRemovalState > 0 && piece->mSprite.mSpriteId == gBoard.mMatchSpriteId &&
        neighbor->mType == piece->mType && neighbor->mRemovalState < 0) {
        return TRUE;
    }
    if (piece->mType < 7 && neighbor->mType == piece->mType + 7) {
        return TRUE;
    }
    if (piece->mType > 7 && piece->mType != 14 &&
        (neighbor->mType == piece->mType - 7 || neighbor->mType == piece->mType)) {
        return TRUE;
    }
    return FALSE;
}

void RemoveMatchesAt(u8 col, u8 row) {
    Piece *cell = &gBoard.mGrid[col][row];

    if (cell->mType != 0) {
        if (cell->mType == 14) {
            if (row < BOARD_ROWS - 1) {
                u8 removeType = 0;
                u8 belowType = gBoard.mGrid[col][row + 1].mType;

                if (belowType < 7) {
                    removeType = belowType;
                } else if (belowType > 7) {
                    removeType = belowType - 7;
                }
                RemovePiecesOfType(removeType);
                StartPieceRemoval(cell);
                return;
            }
            StartPieceRemoval(cell);
            return;
        }
        if (col != 0) {
            int leftCol = col - 1;

            if (PiecesMatch(col, row, leftCol, row)) {
                StartPieceRemoval(cell);
                StartPieceRemoval(&gBoard.mGrid[leftCol][row]);
            }
        }
        if (col < BOARD_COLS - 1) {
            int rightCol = col + 1;

            if (PiecesMatch(col, row, rightCol, row)) {
                StartPieceRemoval(cell);
                StartPieceRemoval(&gBoard.mGrid[rightCol][row]);
            }
        }
        if (row != 0) {
            int upRow = row - 1;

            if (PiecesMatch(col, row, col, upRow)) {
                StartPieceRemoval(cell);
                StartPieceRemoval(&gBoard.mGrid[col][upRow]);
            }
        }
        if (row < BOARD_ROWS - 1) {
            int downRow = row + 1;

            if (PiecesMatch(col, row, col, downRow)) {
                StartPieceRemoval(cell);
                StartPieceRemoval(&gBoard.mGrid[col][downRow]);
            }
        }
    }
}

// Removes the matches around every cell of rows 9..1 (row 0 is handled by PlacePiece).
void RemoveAllMatches(void) {
    int col;
    int row;

    for (col = 0; col < BOARD_COLS; col++) {
        for (row = BOARD_ROWS - 1; row > 0; row--) {
            RemoveMatchesAt(col, row);
        }
    }
}

void StartAllPieceFalls(void) {
    int col;
    int row;

    for (col = 0; col < BOARD_COLS; col++) {
        for (row = 0; row < BOARD_ROWS; row++) {
            StartPieceFall(col, row);
        }
    }
}

// Redraws every cell, and every falling piece of mList while there are any, at its position.
void DrawBoard(void) {
    int i, j;
    for (i = 0; i < BOARD_COLS; i++) {
        for (j = 0; j < BOARD_ROWS; j++) {
            DrawPiece(&gBoard.mGrid[i][j], gBoard.mGrid[i][j].mPos.x >> 8, gBoard.mGrid[i][j].mPos.y >> 8, 1, 0);
        }
    }
    if (gBoard.mCount != 0) {
        for (j = 0; j < PIECE_LIST_SIZE; j++) {
            DrawPiece(&gBoard.mList[j], gBoard.mList[j].mPos.x >> 8, gBoard.mList[j].mPos.y >> 8, 1, 0);
        }
    }
}

// Advances the falling pieces of mList while any are active, otherwise the cells of the board.
void UpdateBoard(void) {
    int i, k;
    if (gBoard.mCount != 0) {
        for (i = 0; i < PIECE_LIST_SIZE; i++) {
            if (gBoard.mList[i].mType != 0 && DropPiece(&gBoard.mList[i])) {
                SetPieceType(&gBoard.mList[i], 0);
                if (--gBoard.mCount == 0) {
                    StartAllPieceFalls();
                    if (gBoard.mCount == 0) {
                        RemoveAllMatches();
                    }
                    return;
                }
            }
        }
    } else {
        for (i = 0; i < BOARD_COLS; i++) {
            for (k = BOARD_ROWS - 1; k >= 0; k--) {
                if (gBoard.mGrid[i][k].mType != 0) {
                    Piece *piece = &gBoard.mGrid[i][k];
                    if (piece->mRemovalState > 0) {
                        if (piece->mSprite.mEnded != 0) {
                            piece->mRemovalState = 0;
                        }
                        if (piece->mSprite.mSpriteId == gBoard.mMatchSpriteId) {
                            RemoveMatchesAt(i, k);
                        } else if (piece->mRemovalState == 0) {
                            ClearCell(i, k);
                            gBoard.mRemovingCount--;
                        }
                    } else if (gBoard.mRemovingCount == 0) {
                        StartPieceFall(i, k);
                    }
                }
            }
        }
    }
}

// Starts the end slide with whether the score reached the threshold.
void EndFallingBlocks(int unused) {
    StartModeSlide(0, gBoard.mScore >= gBoard.mScoreThreshold);
}

// Starts the board screen: loads the stage settings, clears the cells and the falling-piece list and sets the
// counters.
void SetupFallingBlocks(void) {
    int i, j;
    s32 level;
    int total;
    int stagger;
    level = gGameWork.mSelectedStageIndex;
    if (level < 0) {
        level = 0;
    }
    gBoard.mStage = gStages[level].mInfo;
    gBoard.mTableRow = gBoard.mStage.mGrade - 1;
    if (gModeInfo.mTableRow < 0 || gBoard.mTableRow >= 12) {
        OS_Terminate();
    }
    ResetAndSetupGraphics(0, gBoard.mStage.mKind + 0x1cb, gBoard.mStage.mStageId + 0xdb3, 64, 16, 2, 130);
    SetupGxDisplay();
    RequestTrack(3, 76);
    SetScreenWeightRegisters(2, 16);
    for (i = 0; i < BOARD_COLS; i++) {
        for (j = 0; j < BOARD_ROWS; j++) {
            SetPieceType(&gBoard.mGrid[i][j], 0);
        }
    }
    gBoard.mUnk_4300 = ~13;
    gBoard.mUnk_42fc = 67;
    gBoard.mUnk_4308 = 186;
    gBoard.mUnk_4304 = 187;
    gBoard.mRemovingCount = 0;
    for (i = 0; i < PIECE_LIST_SIZE; i++) {
        SetPieceType(&gBoard.mList[i], 0);
    }
    gBoard.mCount = 0;
    gBoard.mMatchSpriteId = 3738;
    StartSprite(&gBoard.mPairMarker, gSpriteScripts[26]);
    gBoard.mTypeCount = GetFallingBlocksValue(gBoard.mTableRow, 2);
    stagger = GetFallingBlocksValue(gBoard.mTableRow, 3);
    gBoard.mEndTimer = gBoard.mEndFrameCount = GetFallingBlocksValue(gBoard.mTableRow, 5) * 60000 / 1000;
    gBoard.mUnk_0c = -12800;
    gBoard.mScore = 0;
    gBoard.mScoreThreshold = GetFallingBlocksValue(gBoard.mTableRow, 6);
    gBoard.mUnk_18 = 0;
    gBoard.mRaisedGapMin = GetFallingBlocksValue(gBoard.mTableRow, 8);
    gBoard.mRaisedGapLimit = GetFallingBlocksValue(gBoard.mTableRow, 9);
    gBoard.mRaisedGapRemaining = PickRaisedGap();
    gBoard.mRemoverGapMin = GetFallingBlocksValue(gBoard.mTableRow, 10);
    gBoard.mRemoverGapLimit = GetFallingBlocksValue(gBoard.mTableRow, 11);
    gBoard.mRemoverGapRemaining = PickRemoverGap();
    gBoard.mFallSpeed = GetFallingBlocksValue(gBoard.mTableRow, 4) << 8;
    gBoard.mPieceScore = GetFallingBlocksValue(gBoard.mTableRow, 7);
    gBoard.mRemovedCount = 0;
    total = RandomRange(GetFallingBlocksValue(gBoard.mTableRow, 12), GetFallingBlocksValue(gBoard.mTableRow, 13));
    for (i = 0; i < 6; i++) {
        if (i < gBoard.mTypeCount - 1) {
            gBoard.mTypeRemovalsRemaining[i] = RandomRange(total / 8, total / 2);
            total -= gBoard.mTypeRemovalsRemaining[i];
        } else if (i == gBoard.mTypeCount - 1) {
            gBoard.mTypeRemovalsRemaining[i] = total;
        } else {
            gBoard.mTypeRemovalsRemaining[i] = -1;
        }
    }
    PickNextPair();
    if (stagger > 0) {
        FillStartingBoard((u8) ((stagger - 1 < 1 ? stagger - 1 : 1) < 0 ? 0 : (stagger - 1 < 1 ? stagger - 1 : 1)));
    }
    CellToBoardPos(2, 0, &gBoard.mPair.mPos);
    gBoard.mPair.mPos.y -= 5 << 10;
    StartModeSlide(1, 0);
}

void DrawFallingBlocks(void) {
    DrawModeScoreAndTime(gGameWork.mSelectedStageIndex, gBoard.mScore, gModeSelectState.mScoreThreshold,
                         gBoard.mEndTimer, 2);
    DrawPair(&gBoard.mNextPair, 2, 0);
    DrawBoard();
    DrawPair(&gBoard.mPair, 1, 1);
}

void UpdateFallingBlocks(void) {
    static s32 sUnused;
    static s32 sFirstPairTaken;
    char buf[32];
    int slideState;
    int busy;
    Pair *cursor = &gBoard.mPair;
    ModeSelectScoreNop(gBoard.mScore);
    slideState = GetModeSlideState();
    if (slideState != MODE_SLIDE_STATE_NONE) {
        DrawFallingBlocks();
        busy = UpdateModeSlide(1);
        if (slideState == MODE_SLIDE_STATE_END && busy == 0) {
            StartResultScreen(GetScoreThresholdMet(), gBoard.mScore);
            return;
        }
        if (slideState == MODE_SLIDE_STATE_START) {
            sFirstPairTaken = 0;
            return;
        }
        return;
    }
    gBoard.mUnk_0c += 0x355;
    if (gBoard.mUnk_0c > 0x2000) {
        gBoard.mUnk_0c = 0x2000;
    }
    if (sFirstPairTaken == 0) {
        sFirstPairTaken = 1;
        TakeNextPair();
    }
    if (--gBoard.mEndTimer == 0) {
        EndFallingBlocks(1);
    }
    DropPair(cursor);
    if (gBoard.mPairState == 1) {
        gBoard.mRemovedCount = 0;
        RemoveMatchesAt(gBoard.mFirstPieceCell.x, gBoard.mFirstPieceCell.y);
        RemoveMatchesAt(gBoard.mSecondPieceCell.x, gBoard.mSecondPieceCell.y);
        gBoard.mPairState++;
    } else if (gBoard.mPairState == 2) {
        if (IsBoardSettled()) {
            if (gBoard.mRemovedCount >= 6) {
                AddCappedAt5999(&gBoard.mEndTimer, 300);
                sprintf(buf, "+%d'", 5);
                AddTextObjSlot(buf, 2, gFont02f6, 30, gBoard.mPair.mPos.x >> 8, gBoard.mPair.mPos.y >> 8, 0, -128, 100,
                               1, 0);
            }
            gBoard.mRemovedCount = 0;
            TakeNextPair();
        }
    }
    UpdateBoard();
    if (gSystemState.mKeysPressed & 0x20) {
        MovePairLeft(cursor);
    } else if (gSystemState.mKeysPressed & 0x10) {
        MovePairRight(cursor);
    }
    if (gSystemState.mKeysDown & 0x80) {
        gBoard.mPair.mSpeed = 25 << 12;
    } else if (gSystemState.mKeysPressed & 0x40) {
        DropPairUntilLanded(cursor);
    } else {
        gBoard.mPair.mSpeed = gBoard.mFallSpeed;
    }
    if (gSystemState.mKeysPressed & 1) {
        TurnPairClockwise(cursor);
    } else if (gSystemState.mKeysPressed & 2) {
        TurnPairCounterclockwise(cursor);
    }
    DrawFallingBlocks();
}

void LeaveFallingBlocks(void) {
    SetFaded(3);
    ReleaseGxPool();
}

int GetFallingBlocksScoreThreshold(u8 tableRow) {
    return GetFallingBlocksValue(tableRow, 6);
}
