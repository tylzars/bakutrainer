#include <Main/Save/save_blocks.h>
#include <Main/System/screen_fade.h>
#include <Main/System/bg_image.h>
#include <Main/System/system_init.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/System/game_util.h>
#include <Main/System/sound_control.h>
#include <Main/System/state_flow.h>
#include <Main/Scene/page_viewer.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Input/touch_buttons.h>

// Touch button ids of the page screen: leave, and show the next page.
#define PAGE_VIEWER_BUTTON_LEAVE 0x600
#define PAGE_VIEWER_BUTTON_NEXT 0x601
// Image id of the first page, and the frames before the next-page button appears.
#define PAGE_VIEWER_FIRST_IMAGE 0x1e9
#define PAGE_VIEWER_NEXT_DELAY 120
// Number of pages: images 0x1e9 to 0x1f3, shown in turn by button 0x601.
#define PAGE_VIEWER_PAGE_COUNT 11

PageViewState gPageViewState;

void SetupPageViewer(void) {
    UpdateSystemAndWait();
    SetFaded(3);
    ResetKeys();
    ResetVramBanks();
    ReleaseTextureLayers();
    SetLcdSwap(1);
    LoadImage(0xdaa, 3);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 2, 1);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 2, 2);
    RequestTrack(1, 0x80);
    gPageViewState.mPageIndex = 0;
    StartPageViewerState(1);
    if (gGameWork.mSaveRequested == TRUE) {
        RunSaveScreen(0);
        gGameWork.mSaveRequested = FALSE;
    }
}

// The state 0 branch (button 0x600 at 0x80, 0x60) never runs (see StartPageViewerState).
void DrawPageViewerButtons(void) {
    PageViewState *pageViewState = &gPageViewState;
    switch (gPageViewState.mState) {
        case 0:
            DrawButton(0x80, 0x60, PAGE_VIEWER_BUTTON_LEAVE, 0xf8e, 0, 0, 0, 1);
            break;
        case 1:
            DrawButton(0, 0xa1, PAGE_VIEWER_BUTTON_LEAVE, 14, 0, 0, 90, 1);
            if (pageViewState->mNextPageTimer == 0) {
                DrawButton(0xff, 0xa1, PAGE_VIEWER_BUTTON_NEXT, 21, 0, 0, 0x17d, 1);
            }
            break;
    }
}

// Button 0x600 leaves for game state 10 when gGameWork.mViewerReturnsToMap is set (clearing it), else for the title
// screen (state 1). 0x601 shows the next page.
void UpdatePageViewer(void) {
    PageViewState *pageViewState = &gPageViewState;
    DrawPageViewerButtons();
    switch (gPageViewState.mState) {
        case 0:
            if (TestButton(TOUCH_RELEASED, PAGE_VIEWER_BUTTON_LEAVE) != 0) {
                pageViewState->mPageIndex = 0;
                StartPageViewerState(1);
            }
            break;
        case 1:
            if (TestButton(TOUCH_RELEASED, PAGE_VIEWER_BUTTON_LEAVE) != 0) {
                if (gGameWork.mViewerReturnsToMap != FALSE) {
                    gGameWork.mViewerReturnsToMap = FALSE;
                    PushState(GAME_STATE_STAGE_MAP);
                    PopState();
                } else {
                    PushState(GAME_STATE_TITLE_SCREEN);
                    PopState();
                }
            }
            if (pageViewState->mNextPageTimer == 0) {
                if (TestButton(TOUCH_RELEASED, PAGE_VIEWER_BUTTON_NEXT) != 0) {
                    pageViewState->mPageIndex++;
                    if (pageViewState->mPageIndex == PAGE_VIEWER_PAGE_COUNT) {
                        pageViewState->mPageIndex = 0;
                    }
                    StartPageViewerState(1);
                }
            } else {
                pageViewState->mNextPageTimer--;
            }
            break;
    }
}

// Every call passes 1 (load the page's image and start the next-page countdown), so state 0 is never entered in this
// build.
void StartPageViewerState(int state) {
    PageViewState *pageViewState = &gPageViewState;
    SetFaded(3);
    switch (state) {
        case 0:
            break;
        case 1:
            LoadImageEx(pageViewState->mPageIndex + PAGE_VIEWER_FIRST_IMAGE, 3, 0, 2);
            pageViewState->mNextPageTimer = PAGE_VIEWER_NEXT_DELAY;
            break;
    }
    pageViewState->mState = state;
}

void LeavePageViewer(void) {
    SetFaded(3);
}
