#include <nitro/os.h>
#include <nitro/fs.h>
#include <nitro/gx.h>
#include <nitro/mi.h>
#include <nitro/pm.h>
#include <nitro/rtc.h>
#include <nitro/snd.h>
#include <nitro/tp.h>
#include <stdio.h>
#include <Main/Save/save_blocks.h>
#include <Main/System/screen_fade.h>
#include <Main/System/bg_image.h>
#include <Main/System/system_init.h>
#include <Main/System/game_util.h>
#include <Main/System/prompt_screen.h>
#include <Main/Scene/stage_camera.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/System/state_flow.h>
#include <Main/Scene/stage_map_menu.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Map/map_entries.h>
#include <Main/Map/map_floor.h>
#include <Main/Graphics/script_data.h>
#include <Main/Input/touch_buttons.h>

// Matching: gMapMenuLookAt is defined before gMapMenuCameraPos, so the compiler's size sort places gMapMenuCameraPos
// at the lower address, as in the original.
Vec3 gMapMenuLookAt;
Vec3 gMapMenuCameraPos;
s32 gRecapFrameIndex;

void UpdateMapMenu(void) {
    static int prevSel = -1;
    DrawParams dp;
    Vec3 pos;
    char buf[0x20];
    u32 i;
    u32 j;
    MapMenu *mapMenu = &gGameWork.mMapMenu;
    StageMapView *mapView = &gGameWork.mStageMapView;

    UpdateMapCursorAndCamera(&gMapMenuLookAt, &gMapMenuCameraPos);
    DrawMap(gMapState.mCamera.mLookAt.x, gMapState.mCamera.mLookAt.z);
    prevSel = gGameWork.mSelectedNodeIndex;
    gGameWork.mSelectedNodeIndex = -1;
    for (i = 0; i < MAP_NODE_COUNT; i++) {
        if (i < gGameWork.mReachedNodeIndex) {
            DrawModelFileAtMapEntry(0xde6, i + MAP_NODE_POS_ID, 0, 0, 0x1000, 0);
        } else if (i == gGameWork.mReachedNodeIndex) {
            GetMapEntryPosById(i + MAP_NODE_POS_ID, &dp.mPos);
            SetDrawParams(&dp, dp.mPos.x, dp.mPos.y, dp.mPos.z, 0x1000, 0, 0, gSystemState.mElapsedFrames % 400, 0x100);
            UpdateAndDrawModel(&mapMenu->mReachedNodeModel, &dp, 0);
        } else {
            DrawModelFileAtMapEntry(0xde3, i + MAP_NODE_POS_ID, 0, 0, 0x1000, 0);
        }
        if (i < gGameWork.mReachedNodeIndex || i == gGameWork.mReachedNodeIndex) {
            GetMapEntryPosById(i + MAP_NODE_POS_ID, &pos);
            if (MaxAbsDeltaXz(&mapMenu->mCursor.mPos, &pos) < 0x3200) {
                gGameWork.mSelectedNodeIndex = i;
            }
        }
    }
    if (gGameWork.mSelectedNodeIndex != -1 && mapMenu->mDelayTimer == 0) {
        if (gGameWork.mSelectedNodeIndex != prevSel) {
            PlayWaveKeepAlive(0x167, 0x64, 0, 0x40, 0xffff, 0);
        }
        if (mapMenu->mCursorSnapped == FALSE) {
            GetMapEntryPosById(gGameWork.mSelectedNodeIndex + MAP_NODE_POS_ID, &pos);
            mapMenu->mCursor.mPos.x = pos.x;
            mapMenu->mCursor.mPos.z = pos.z;
            mapMenu->mCursor.mPos.y = GetFloorHeight(mapMenu->mCursor.mPos.x, mapMenu->mCursor.mPos.z,
                                                     mapMenu->mCursor.mPos.y + 0x32000, 0, 0, 0) +
                                      0x1900;
            mapMenu->mCursorSnapped = TRUE;
            mapMenu->mNodeInfoHidden = FALSE;
            mapMenu->mTargetBlend = 0x100;
            mapMenu->mCursorXPerFrame = 0;
            mapMenu->mCursorZPerFrame = 0;
            mapView->mMapButtonOffsetX = 0x28;
            StartSprite(&mapMenu->mNodeInfoSprite, gSpriteScripts[0]);
            StartSprite(&mapMenu->mUndrawnNodeSprite, gSpriteScripts[1]);
        }
        if (mapMenu->mNodeInfoHidden == FALSE) {
            int nodeValue0xe = GetNodeValue(gGameWork.mSelectedNodeIndex, 0xe);
            int nodeValue7 = GetNodeValue(gGameWork.mSelectedNodeIndex, 7);

            if (mapMenu->mNodeInfoSprite.mEnded == 0) {
                DrawSprite(UpdateSprite(&mapMenu->mNodeInfoSprite), 0, 7, 0xfa, 2);
            } else {
                DrawSprite(nodeValue0xe + 0xed6, 0, 7, 0xfa, 2);
                DrawSprite(nodeValue7 + 0xedc, 0, 7, 0xfa, 2);
                DrawText(0x72, 0x1c, gFont04b4, GetText(0x46), 2, 0xf0, 0x10, 2);
                sprintf(buf, "%d", gGameWork.mSelectedNodeIndex + 1);
                DrawText(0x72, 0x3b, gNumberFont0a71, buf, 2, 0xf0, 0x10, 2);
            }
            for (j = 0; j < 3; j++) {
                int stageId = GetSelectedNodeStageId(j);

                if (stageId >= 0) {
                    int stageKind = GetFileValue(STAGE_TABLE_FILE, stageId * STAGE_TABLE_ROW_SIZE + STAGE_COLUMN_KIND);
                    int stageValue =
                        GetFileValue(STAGE_TABLE_FILE, stageId * STAGE_TABLE_ROW_SIZE + STAGE_COLUMN_VALUE);

                    DrawSprite(stageId + 0x1089, j * 0x37 + 0x22, 0x85, 0xfa, 2);
                    DrawSprite(0x41088, j * 0x37 + 0x22, 0x85, 0xfc, 2);
                    DrawSprite(stageKind + 0x11a1, j * 0x37 + 0x13, 0x56, 0xfa, 2);
                    sprintf(buf, "%d", stageValue);
                    DrawText(j * 0x37 + 0x13, 0x56, gNumberFont0a82, buf, 0, 0x60, 0, 2);
                }
            }
            EaseToward(&mapView->mMapButtonOffsetX, 0, 4);
            DrawButton(mapView->mMapButtonOffsetX + 0xff, 0xa1, 0x101, 0x15, 0, 0, 0x17d, 1);
            DrawButton(-mapView->mMapButtonOffsetX, 0xa1, 0x102, 0xe, 0, 0, 0x5a, 1);
        } else {
            DrawText(0x5a, 0x5a, gFont0751, GetText(0x47), 2, 0xc8, 0x10, 2);
        }
    } else {
        mapMenu->mCursorSnapped = FALSE;
        DrawText(0x5a, 0x5a, gFont0751, GetText(0x47), 2, 0xc8, 0x10, 2);
    }
    if (mapMenu->mNodeInfoHidden == TRUE) {
        EaseToward(&mapView->mMapButtonOffsetX, 0, 4);
        DrawButton(-mapView->mMapButtonOffsetX, 0xa1, 0x102, 0xe, 0, 0, 0x5a, 1);
    }
    UpdateMapMenuInput();
}

void LeaveMapMenu(void) {
    ResetScreenObjAndAnimSlots();
    ResetVramBanks();
}

void UpdateMapMenuInput(void) {
    MapMenu *mapMenu = &gGameWork.mMapMenu;
    StageMapView *mapView = &gGameWork.mStageMapView;
    if (TestButton(TOUCH_RELEASED, 0x101)) {
        mapMenu->mNodeInfoHidden = TRUE;
        mapMenu->mTargetBlend = 0x200;
        gGameWork.mNodeState = 1;
        SetStateFlag(1);
    }
    if (TestButton(TOUCH_RELEASED, 0x102)) {
        if (mapMenu->mNodeInfoHidden == FALSE) {
            mapMenu->mNodeInfoHidden = TRUE;
            mapMenu->mTargetBlend = 0x200;
            mapView->mMapButtonOffsetX = 0x28;
        } else {
            PushState(GAME_STATE_STAGE_MAP);
            PopState();
        }
    }
    if (gSystemState.mTouchPressed == TRUE) {
        if (TestButton(TOUCH_PRESSED, 0x101) == FALSE && TestButton(TOUCH_PRESSED, 0x102) == FALSE) {
            gGameWork.mStageMapView.mCameraEaseDivisor = 0x10;
            gGameWork.mButtonsEnabled = FALSE;
            mapMenu->mDelayTimer = 0;
        }
    }
    if (gSystemState.mTouchDown == FALSE && gSystemState.mTouchReleased == FALSE) {
        gGameWork.mButtonsEnabled = TRUE;
    }
}

void SetupRecap(void) {
    SetFaded(3);
    UpdateSystemAndWait();
    ResetKeys();
    ResetVramBanks();
    ReleaseTextureLayers();
    SetLcdSwap(0);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0x82, 1);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0x82, 2);
    LoadImage(0x237, 3);
    gRecapFrameIndex = -8;
}

void UpdateRecap(void) {
    int sel;

    DrawText(0x7f, 0x3a, gFont02f6, "Recap", 2, 0xf0, 0x10, 1);
    sel = GetNodeValue(gGameWork.mReachedNodeIndex, 0xf);
    if (sel != -1) {
        gRecapFrameIndex += gSystemState.mElapsedFrames % 3 / 2;
        if (gRecapFrameIndex >= 0) {
            if (gRecapFrameIndex <= 8) {
                DrawSprite(0xfa7 - gRecapFrameIndex, 0x7f, 0x62, 0x64, 1);
            } else {
                DrawSprite(sel + 0x1089, 0x7f, 0x62, 0x64, 1);
            }
        }
        DrawSprite(0x1088, 0x7f, 0x62, 0x66, 1);
    } else {
        DrawSprite(0x1088, 0x7f, 0x62, 0x66, 1);
    }
    DrawButton(0xff, 0xa1, 0x101, 0x15, 0, 0, 0x17d, 1);
    if (TestButton(TOUCH_RELEASED, 0x101)) {
        SetStateFlag(1);
    }
}

void LeaveRecap(void) {
    ResetScreenObjAndAnimSlots();
}
