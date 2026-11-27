#include <nitro/os.h>
#include <Main/clib.h>
#include <Main/Save/save_blocks.h>
#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/System/system_init.h>
#include <Main/System/bg_image.h>
#include <Main/System/prompt_screen.h>
#include <Main/Minigame/three_in_row.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Graphics/script_data.h>

// Pixel position of the board's top left cell, and the size of a cell.
#define BOARD_ORIGIN_X 0x54
#define BOARD_ORIGIN_Y 0x20
#define CELL_PIXELS 32
u8 gShapeCellCounts[SHAPE_COUNT];
ThreeInRow gThreeInRow;

const u8 gShapeCellOffsets[SHAPE_CELLS] = {0, 1, 2, 4, 5, 6, 8, 9, 10};
const u8 gBoardTemplate[GRID_BYTES] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1, 1};
const u8 gShapeMasks[SHAPE_COUNT][SHAPE_CELLS] = {
    {1, 1, 0, 0, 0, 0, 0, 0, 0}, {1, 0, 0, 1, 0, 0, 0, 0, 0}, {1, 1, 1, 0, 0, 0, 0, 0, 0}, {1, 0, 0, 1, 0, 0, 1, 0, 0},
    {0, 1, 0, 1, 1, 0, 0, 0, 0}, {1, 0, 0, 1, 1, 0, 0, 0, 0}, {1, 1, 0, 1, 0, 0, 0, 0, 0}, {1, 1, 0, 0, 1, 0, 0, 0, 0},
    {1, 0, 0, 1, 1, 0, 1, 0, 0}, {1, 1, 1, 0, 1, 0, 0, 0, 0}, {0, 1, 0, 1, 1, 0, 0, 1, 0}, {0, 1, 0, 1, 1, 1, 0, 0, 0},
};

// Places random shapes, each at the first position where it fits, on a copy of the previous board (board n holds the
// first n shapes), until the last board is full. A placement that closes in an empty cell is rejected. Fills recs and
// returns the number of shapes placed.
int PlaceRandomShapes(u8 *boards, ShapeRec *recs) {
    int cellOffset, j, x, y, k;
    int placed;
    int filledCells;
    u32 shape;
    u8 *board;
    const u8 *mask;

    memcpy(boards, gBoardTemplate, GRID_BYTES);
    memcpy(boards + GRID_BYTES, boards, (GRID_PIECES - 1) * GRID_BYTES);
    for (j = 0; j < SHAPE_COUNT; j++) {
        int sum = 0;
        for (y = 0; y < SHAPE_CELLS; y++) {
            sum += gShapeMasks[j][y];
        }
        gShapeCellCounts[j] = sum;
    }
    placed = 0;
    do {
        shape = RandomRange(0, SHAPE_COUNT - 1);
        mask = gShapeMasks[shape];
        for (y = 0; y < GRID_ROWS; y++) {
            for (x = 0; x < GRID_COLS; x++) {
                cellOffset = placed * GRID_BYTES + y * 4 + x;
                board = boards + cellOffset;
                if (!((board[0] & mask[0]) | (board[1] & mask[1]) | (board[2] & mask[2]) | (board[4] & mask[3]) |
                      (board[5] & mask[4]) | (board[6] & mask[5]) | (board[8] & mask[6]) | (board[9] & mask[7]) |
                      (board[10] & mask[8]))) {
                    recs[placed].mX = x * CELL_PIXELS + BOARD_ORIGIN_X;
                    recs[placed].mY = y * CELL_PIXELS + BOARD_ORIGIN_Y;
                    recs[placed].mShapeIndex = shape;
                    recs[placed].mFreeCellCount = gShapeCellCounts[shape];
                    memcpy(boards + (placed * GRID_BYTES + GRID_BYTES), ((u8(*)[GRID_BYTES]) boards)[placed],
                           GRID_BYTES);
                    for (k = 0; k < SHAPE_CELLS; k++) {
                        if (mask[k] != 0) {
                            board[gShapeCellOffsets[k] + GRID_BYTES] = (placed << 4) + CELL_FREE;
                        }
                    }
                    filledCells = 0;
                    for (k = 0; k < GRID_ROWS; k++) {
                        for (j = 0; j < GRID_COLS; j++) {
                            u8 *cell = boards + ((placed + 1) * GRID_BYTES + k * 4 + j);
                            filledCells += *cell & CELL_STATE_MASK;
                            if (*cell == 0 && cell[1] != 0 && cell[4] != 0 && (j == 0 || cell[-1] != 0) &&
                                (k == 0 || cell[-4] != 0)) {
                                goto reject;
                            }
                        }
                    }
                    placed++;
                reject:
                    y = PIECE_GONE;
                    x = PIECE_GONE;
                }
            }
        }
    } while (filledCells < SHAPE_COUNT);
    return placed;
}

// Returns 2 when player has three cells in a line (across, down or diagonal); every shape record is then marked
// PIECE_GONE and the board cleared. Otherwise returns 1 for the first shape whose cells are all taken, clearing its
// cells and marking its record PIECE_GONE; else 0.
int CheckAndClearLineOrFilledShape(int count, ShapeRec *recs, u8 *board, int player) {
    int found = FALSE;
    int x, y, i, k;

    for (y = 0; y < GRID_ROWS; y++) {
        for (x = 0; x < GRID_COLS; x++) {
            u8 *cell;
            cell = board + (x + y * 4);
            if ((x == 0 && (cell[0] & CELL_STATE_MASK) == player && (cell[1] & CELL_STATE_MASK) == player &&
                 (cell[2] & CELL_STATE_MASK) == player) ||
                (y < 2 && (cell[0] & CELL_STATE_MASK) == player && (cell[4] & CELL_STATE_MASK) == player &&
                 (cell[8] & CELL_STATE_MASK) == player) ||
                (x == 0 && y < 2 && (cell[0] & CELL_STATE_MASK) == player && (cell[5] & CELL_STATE_MASK) == player &&
                 (cell[10] & CELL_STATE_MASK) == player) ||
                (x == 0 && y >= 2 && (cell[0] & CELL_STATE_MASK) == player && (cell[-3] & CELL_STATE_MASK) == player &&
                 (cell[-6] & CELL_STATE_MASK) == player)) {
                y = PIECE_GONE;
                found = TRUE;
                x = PIECE_GONE;
            }
        }
    }
    if (found == TRUE) {
        for (i = 0; i < GRID_PIECES; i++) {
            recs->mShapeIndex = PIECE_GONE;
            recs++;
        }
        memset(board, 0, GRID_BYTES);
        return 2;
    }
    for (i = 0; i < count; i++) {
        const u8 *mask;
        u8 *origin;
        if (recs[i].mShapeIndex == PIECE_GONE) {
            continue;
        }
        mask = gShapeMasks[recs[i].mShapeIndex];
        origin =
            board + ((recs[i].mX - BOARD_ORIGIN_X) / CELL_PIXELS + (recs[i].mY - BOARD_ORIGIN_Y) / CELL_PIXELS * 4);
        for (k = 0; k < SHAPE_CELLS; k++) {
            if (mask[k] == 1 && (origin[gShapeCellOffsets[k]] & CELL_STATE_MASK) < CELL_HUMAN) {
                break;
            }
        }
        if (k == SHAPE_CELLS) {
            for (k = 0; k < SHAPE_CELLS; k++) {
                if (mask[k] == 1) {
                    origin[gShapeCellOffsets[k]] = 0;
                }
            }
            recs[i].mShapeIndex = PIECE_GONE;
            return 1;
        }
    }
    return 0;
}

int EvaluateMove(u8 *board, int player, ShapeRec *recs, int moveCol, int moveRow) {
    int hi = board[moveCol + moveRow * 4] >> 4;
    int row;
    int col;
    u8 *cell;
    u8 startCell;
    u8 midCell;
    u8 endCell;
    int startPiece;
    int midPiece;
    int endPiece;

    for (row = 0; row < GRID_ROWS; row++) {
        for (col = 0; col < GRID_COLS; col++) {
            cell = board + (col + row * 4);
            startCell = cell[0];
            startPiece = startCell >> 4;
            if ((startCell & CELL_STATE_MASK) != player || (startPiece != hi && recs[startPiece].mFreeCellCount == 0)) {
                continue;
            }
            midCell = cell[1];
            endCell = cell[2];
            if (col == 0 && (midCell & CELL_STATE_MASK) == player && (endCell & CELL_STATE_MASK) == player) {
                midPiece = midCell >> 4;
                endPiece = endCell >> 4;
                if ((midPiece == hi || recs[midPiece].mFreeCellCount != 0) &&
                    (endPiece == hi || recs[endPiece].mFreeCellCount != 0)) {
                    return SCORE_WIN;
                }
            }
            midCell = cell[4];
            endCell = cell[8];
            if (row < 2 && (midCell & CELL_STATE_MASK) == player && (endCell & CELL_STATE_MASK) == player) {
                midPiece = midCell >> 4;
                endPiece = endCell >> 4;
                if ((midPiece == hi || recs[midPiece].mFreeCellCount != 0) &&
                    (endPiece == hi || recs[endPiece].mFreeCellCount != 0)) {
                    return SCORE_WIN;
                }
            }
            midCell = cell[5];
            endCell = cell[10];
            if (col == 0 && row < 2 && (midCell & CELL_STATE_MASK) == player && (endCell & CELL_STATE_MASK) == player) {
                midPiece = midCell >> 4;
                endPiece = endCell >> 4;
                if ((midPiece == hi || recs[midPiece].mFreeCellCount != 0) &&
                    (endPiece == hi || recs[endPiece].mFreeCellCount != 0)) {
                    return SCORE_WIN;
                }
            }
            midCell = cell[-3];
            endCell = cell[-6];
            if (col == 0 && row >= 2 && (midCell & CELL_STATE_MASK) == player &&
                (endCell & CELL_STATE_MASK) == player) {
                midPiece = midCell >> 4;
                endPiece = endCell >> 4;
                if ((midPiece == hi || recs[midPiece].mFreeCellCount != 0) &&
                    (endPiece == hi || recs[endPiece].mFreeCellCount != 0)) {
                    return SCORE_WIN;
                }
            }
        }
    }
    if (recs[hi].mFreeCellCount == 0) {
        return SCORE_LOSS_PIECE;
    }
    return 0;
}

// Tries each free cell for player and scores it with EvaluateMove. Below mSearchDepth and short of a win, it then
// subtracts the other player's best reply after a 0 score, or adds the same player's next move otherwise. Returns the
// best score (0 when no cell is free). At depth 0 it also stores the best cell in mMoveCell.
int FindBestMove(ShapeRec *recs, u8 *board, int player, u32 depth) {
    int x, y;
    int bestPos;
    int pos;
    int score;
    int other;
    int best = SCORE_NONE;

    if (player == CELL_HUMAN) {
        other = CELL_COMPUTER;
    } else {
        other = CELL_HUMAN;
    }
    for (y = 0; y < GRID_ROWS; y++) {
        for (x = 0; x < GRID_COLS; x++) {
            pos = x + y * 4;
            if ((board[pos] & CELL_STATE_MASK) == CELL_FREE) {
                recs[board[pos] >> 4].mFreeCellCount--;
                board[pos] = (board[pos] & 0xf0) | player;
                score = EvaluateMove(board, player, recs, x, y);
                if (depth < gThreeInRow.mSearchDepth && score < SCORE_WIN) {
                    if (score == 0) {
                        score -= FindBestMove(recs, board, other, depth + 1);
                    } else {
                        score += FindBestMove(recs, board, player, depth + 1);
                    }
                }
                if (score > best) {
                    best = score;
                    bestPos = pos;
                }
                recs[board[pos] >> 4].mFreeCellCount++;
                board[pos] = (board[pos] & 0xf0) | CELL_FREE;
            }
        }
    }
    if (depth == 0) {
        if (best == SCORE_NONE) {
            OS_Terminate();
        }
        gThreeInRow.mMoveCell = bestPos;
    }
    return best == SCORE_NONE ? 0 : best;
}

void StartThreeInRowBoard(void) {
    gThreeInRow.mSearchDepth = 4;
    gThreeInRow.mMoveCell = MOVE_WAITING;
    gThreeInRow.mMoveTimer = 4;
    gThreeInRow.mEmptyCount = 0;
    gThreeInRow.mClearCount = 0;
    gThreeInRow.mTurn++;
    gThreeInRow.mMarkSprite.mEnded = 1;
    gThreeInRow.mShapeCount = PlaceRandomShapes(gThreeInRow.mBoards, gThreeInRow.mShapes);
    memcpy(gThreeInRow.mBoards, gThreeInRow.mBoards + gThreeInRow.mShapeCount * GRID_BYTES, GRID_BYTES);
}

void UpdateThreeInRowBoard(void) {
    ThreeInRow *threeInRow = &gThreeInRow;
    int i;
    int player;
    int cell;
    int result;
    int x, y;

    threeInRow->mEmptyCount = 0;
    for (i = 0; i < 16; i++) {
        if ((i & 3) != 3 && (threeInRow->mBoards[i] & CELL_STATE_MASK) == CELL_EMPTY) {
            threeInRow->mEmptyCount++;
        }
    }
    if (threeInRow->mEmptyCount == GRID_COLS * GRID_ROWS) {
        DrawText(10, 20, gFont0b70, "touche screen to continue", 0, 240, 16, 2);
        if (gSystemState.mTouchPressed != 1) {
            return;
        }
        StartThreeInRowBoard();
    }
    if (threeInRow->mMoveCell & MOVE_WAITING) {
        if (threeInRow->mMoveTimer == 0) {
            if (threeInRow->mTurn & 1) {
                DrawText(10, 20, gFont0b70, "Ordi", 0, 240, 16, 2);
                FindBestMove(threeInRow->mShapes, threeInRow->mBoards, CELL_COMPUTER, 0);
            } else {
                DrawText(10, 20, gFont0b70, "Humain", 0, 240, 16, 2);
                if (gSystemState.mTouchPressed == 1) {
                    x = gSystemState.mTouchX - BOARD_ORIGIN_X;
                    y = gSystemState.mTouchY - BOARD_ORIGIN_Y;
                    cell = x / CELL_PIXELS + y / CELL_PIXELS * 4;
                    if (x >= 0 && x < 0x60 && y >= 0 && y < 0x80 &&
                        (threeInRow->mBoards[cell] & CELL_STATE_MASK) == CELL_FREE) {
                        threeInRow->mMoveCell = cell;
                    }
                }
            }
        } else {
            threeInRow->mMoveTimer--;
        }
    }
    for (i = 0; i < threeInRow->mShapeCount; i++) {
        if (threeInRow->mShapes[i].mShapeIndex != PIECE_GONE) {
            DrawSprite(0xf90 + threeInRow->mShapes[i].mShapeIndex, threeInRow->mShapes[i].mX, threeInRow->mShapes[i].mY,
                       5, 2);
        }
    }
    for (y = 0; y < GRID_ROWS; y++) {
        for (x = 0, i = BOARD_ORIGIN_X; x < GRID_COLS; x++, i += CELL_PIXELS) {
            switch (threeInRow->mBoards[y * 4 + x] & CELL_STATE_MASK) {
                case CELL_HUMAN:
                    DrawSprite(0xf9d, i, y * CELL_PIXELS + BOARD_ORIGIN_Y, 4, 2);
                    break;
                case CELL_COMPUTER:
                    DrawSprite(0xf9c, i, y * CELL_PIXELS + BOARD_ORIGIN_Y, 4, 2);
                    break;
            }
        }
    }
    for (i = 0; i < threeInRow->mClearCount; i++) {
        if (threeInRow->mClearPlayers[i] == CELL_HUMAN) {
            DrawText(20, 30 + i * 12, gFont0b70, "H", 0, 240, 16, 2);
        } else {
            DrawText(20, 30 + i * 12, gFont0b70, "O", 0, 240, 16, 2);
        }
    }
    if (threeInRow->mMoveCell < 0xf) {
        cell = threeInRow->mMoveCell & 0xf;
        player = (threeInRow->mTurn & 1) ? CELL_COMPUTER : CELL_HUMAN;
        StartSprite(&threeInRow->mMarkSprite, (void *) (gModelAndSpriteScripts + 37)[player]);
        threeInRow->mMoveCell |= MOVE_MARK_STARTED;
        threeInRow->mBoards[cell] = (threeInRow->mBoards[cell] & 0xf0) | player;
    }
    if (threeInRow->mMarkSprite.mEnded == 1) {
        return;
    }
    cell = threeInRow->mMoveCell & 0xf;
    DrawSprite(UpdateSprite(&threeInRow->mMarkSprite), (cell & 3) * CELL_PIXELS + BOARD_ORIGIN_X,
               (cell >> 2) * CELL_PIXELS + BOARD_ORIGIN_Y, 0, 2);
    if (threeInRow->mMarkSprite.mEnded == 1) {
        player = (threeInRow->mTurn & 1) ? CELL_COMPUTER : CELL_HUMAN;
        threeInRow->mShapes[threeInRow->mBoards[cell] >> 4].mFreeCellCount--;
        result =
            CheckAndClearLineOrFilledShape(threeInRow->mShapeCount, threeInRow->mShapes, threeInRow->mBoards, player);
        if (result == 0) {
            threeInRow->mTurn++;
        } else {
            threeInRow->mClearPlayers[threeInRow->mClearCount++] = player;
        }
        if (result != 2) {
            threeInRow->mMoveCell |= MOVE_WAITING;
        }
        threeInRow->mMoveTimer = 4;
    }
}

void SetupThreeInRow(void) {
    ReleaseTextureLayers();
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0, 2);
    SetLcdSwap(1);
    LoadImage(0xde8, 1);
    LoadImage(0xde7, 2);
    FadeClearAndWait(2);
    gThreeInRow.mBoards = Alloc(GRID_PIECES * GRID_BYTES);
    gThreeInRow.mTurn = 0;
    StartThreeInRowBoard();
}

void UpdateThreeInRow(void) {
    UpdateThreeInRowBoard();
}

void LeaveThreeInRow(void) {
    Free(&gThreeInRow.mBoards);
    ResetScreenObjAndAnimSlots();
}

void StageCameraActionNop(void) {}
