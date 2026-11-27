#include <nitro/os.h>
#include <Main/System/state_flow.h>
#include <Main/Input/touch_buttons.h>
#include <Main/Save/save_blocks.h>
#include <Main/Input/mic_input.h>
#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/System/bg_image.h>
#include <Main/System/system_init.h>
#include <Main/System/sound_control.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/System/game_util.h>
#include <Main/System/prompt_screen.h>
#include <Main/System/save_data.h>
#include <Main/Scene/stage_progress.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/Scene/language_menu.h>
#include <Main/Scene/move_object.h>
#include <Main/System/save_slot_menu.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/Sound/tracker_player.h>
#include <Main/Map/map_entries.h>
#include <Main/Graphics/script_data.h>
#include <Main/Graphics/gx_pool.h>
#include <Main/clib.h>
#include <Main/Minigame/falling_blocks.h>
#include <Main/Scene/result_screen.h>
#include <Main/Scene/mode_select.h>
#include <Main/Scene/field_objects.h>
#include <Main/Scene/page_viewer.h>
#include <Main/Scene/battle_screen.h>
#include <Main/Minigame/stage_minigame.h>
#include <Main/Scene/stage_scene.h>
#include <Main/Scene/slide_transition.h>
#include <Main/Minigame/three_in_row.h>
#include <Main/Scene/stage_camera.h>
#include <Main/Scene/stage_map_menu.h>

// The prompts (this file's copy).
static const Prompt sPrompts[PROMPT_COUNT] = {
    {0x6c, -1, 0, -1},      {0x71, -1, 0, -1},  {0x96, -1, 0, 0x2f},    {0xb1, -1, 0, -1},      {0xc2, -1, 0, -1},
    {0xef, -1, 0, -1},      {0x10b, -1, 0, -1}, {0x148, -1, 0, -1},     {0x16f, -1, 0, -1},     {0x174, -1, 0, -1},
    {0x17d, -1, 0, -1},     {0x186, -1, 0, -1}, {0x1b3, -1, 0, -1},     {0x1f0, -1, 0, -1},     {0x22d, -1, 0, -1},
    {0x264, -1, 0, -1},     {0x27a, -1, 0, -1}, {0x283, -1, 0, -1},     {0x28c, -1, 0, -1},     {0x2a1, -1, 0, -1},
    {0x2de, -1, 0, -1},     {0x2fa, -1, 0, -1}, {0x311, -1, 0, -1},     {0x31d, -1, 0, -1},     {0x326, -1, 0, -1},
    {0x32f, -1, 0, -1},     {0x34a, -1, 0, -1}, {0x375, -1, 0, -1},     {0x392, -1, 0, -1},     {0x3b6, -1, 0, -1},
    {0x6c, -1, 0, -1},      {0x3d4, -1, 0, -1}, {0x422, -1, 0, -1},     {0x456, -1, 0, -1},     {0x48f, -1, 0, -1},
    {0x4d2, -1, 0, -1},     {0x4e3, -1, 0, -1}, {0x4ea, -1, 0, -1},     {0x509, -1, 0, -1},     {0x517, -1, 0, -1},
    {0x535, -1, 0, -1},     {0x541, -1, 0, -1}, {0x551, -1, 0, -1},     {0x55d, -1, 0, -1},     {0x569, -1, 0, -1},
    {0x573, -1, 0, -1},     {0x57f, -1, 0, -1}, {0x587, 0x1e, 0, 0x3e}, {0x58d, 0x1f, 0, 0x31}, {0x593, 0x1c, 1, 0x32},
    {0x599, 0x1d, 1, 0x33}, {0x59f, -1, 0, -1}, {0x5c2, -1, 0, -1},     {0x5ca, -1, 0, -1},     {0x5d2, -1, 0, -1},
    {0x5da, -1, 0, -1},     {0x5e2, -1, 0, -1}, {0x5ea, -1, 0, -1},     {0x5f2, -1, 0, -1},     {0x5fa, -1, 0, -1},
    {0x602, -1, 0, -1},     {0x60a, -1, 0, -1}, {0x612, 0x1b, 0, 0x30}, {0x618, -1, 0, -1},     {0x620, -1, 0, -1},
    {0x628, -1, 0, -1},     {0x630, -1, 0, -1}, {0x638, -1, 0, -1},     {0x640, -1, 0, -1},     {0x648, -1, 0, -1},
    {0x650, -1, 0, -1},     {0x658, -1, 0, -1}, {0x660, -1, 0, -1},
};

// Objects of this file: state menu, settings, sound control, prompt screen, main loop and model viewer state.
// State of the state menu (game state 2): lists of entries by depth whose leaves push game states, beside the Save and
// Load buttons. mDepth is the number of levels entered. mCardPage 1 shows the Card page instead, 0 the Save and Load
// page; key bit 9 toggles it.
typedef struct StateMenu {
    s32 mUnk_00;
    s32 mDepth;
    s32 mCardPage;
} StateMenu;

// The model viewer's state: the model, the index of the model shown, its rotation and a toggle.
typedef struct SphereModel {
    Model mModel;
    s32 mSphereIndex;
    u16 mAngle;
    u8 mUnk_17e[2];
    s32 mSignalToggle;
} SphereModel;

StateMenu gStateMenu;
LanguageMicAndSaveSlot gLanguageMicAndSaveSlot;
s32 gStateMenuSelection[8];
SoundCtl gSoundCtl;
StageInfo gStateMenuCardInfo;
ModeInfo gModeInfo;
PromptScreen gPromptScreen;
GameFlow gGameFlow;
SphereModel gSphereModel;

// Per game state: whether the main loop runs RunPromptScreen after the state's per-frame handler when key bit 3 is
// pressed.
const u8 gStatePromptScreenEnabled[STATE_COUNT] = {0, 0, 0, 0, 1, 1, 1, 1, 0, 1, 1, 0, 0,
                                                   0, 1, 1, 1, 1, 0, 1, 0, 0, 0, 0, 0};
const StateFunc gStateLeaveFuncs[STATE_COUNT] = {
    NULL,
    LeaveTitleScreen,
    LeaveStateMenu,
    LeavePrompt,
    LeaveMapObjectMode,
    LeaveThreeInRow,
    LeaveMapMenu,
    LeaveRecap,
    NULL,
    LeaveSlotScreen,
    LeaveStageMap,
    NULL,
    LeaveLangMenu,
    LeaveModeSelect,
    LeaveScene,
    LeaveParticleGame,
    LeaveField,
    LeaveFallingBlocks,
    LeaveResultScreen,
    LeaveBattleScreen,
    LeaveSlotNodeStages,
    LeaveSharedModelViewer,
    LeaveBattleModelViewer,
    LeaveSphereModel,
    LeavePageViewer,
};
const StateFunc gStateEnterFuncs[STATE_COUNT] = {
    NULL,
    SetupTitleScreen,
    SetupStateMenu,
    SetupPrompt,
    SetupMapObjectMode,
    SetupThreeInRow,
    SetupMapMenu,
    SetupRecap,
    NULL,
    SetupSlotScreen,
    SetupStageMap,
    NULL,
    SetupLangMenu,
    SetupModeSelect,
    SetupScene,
    SetupParticleGame,
    SetupField,
    SetupFallingBlocks,
    SetupResultScreen,
    SetupBattleScreen,
    SetupSlotNodeStages,
    SetupSharedModelViewer,
    SetupBattleModelViewer,
    SetupSphereModel,
    SetupPageViewer,
};
const StateFunc gStateUpdateFuncs[STATE_COUNT] = {
    NULL,
    UpdateTitleScreen,
    UpdateStateMenu,
    UpdatePrompt,
    UpdateMapObjectMode,
    UpdateThreeInRow,
    UpdateMapMenu,
    UpdateRecap,
    NULL,
    UpdateSlotScreen,
    UpdateStageMap,
    NULL,
    UpdateLangMenu,
    UpdateModeSelect,
    UpdateScene,
    UpdateParticleGame,
    UpdateField,
    UpdateFallingBlocks,
    UpdateResultScreen,
    UpdateBattleScreen,
    UpdateSlotNodeStages,
    UpdateSharedModelViewer,
    UpdateBattleModelViewer,
    UpdateSphereModel,
    UpdatePageViewer,
};

#define SE_COUNT 0x78

// The play functions below keep each entry's gap counters (mCurrentGap, mCallsSincePlay) in the table itself. Every
// entry has one non-zero id, no gap, no random gap and mKeepAlive 0. So in this build the random pick always takes
// mIds[0], every call plays (both counters stay 0), and PlayObjectSe never takes its PlayWaveKeepAlive path.
const SeEntry gSeEntries[SE_COUNT] = {
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x167, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x2d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x29, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10e, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10f, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10e, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10f, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10e, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10f, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10e, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x10f, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x110, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x111, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x112, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x110, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x111, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x112, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x113, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x114, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x115, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x113, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x114, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x115, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x113, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x114, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x115, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x116, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x117, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x118, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x116, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x117, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x118, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x119, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11a, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11b, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x119, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11a, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11b, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x119, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11a, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11b, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11c, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11e, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x11f, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x120, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x121, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x122, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x123, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x124, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x125, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x126, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x127, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x128, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x129, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x12a, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x12b, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x12c, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x12d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x12e, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x12f, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x130, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x131, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x132, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x133, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x134, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x135, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x136, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x137, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x138, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x139, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x13a, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x13b, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x13c, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x13d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x13e, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x13f, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x140, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x141, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x142, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x143, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x144, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x145, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x146, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x147, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x148, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x149, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x14a, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x14b, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x14c, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x14d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x14e, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x14f, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x150, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x151, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x152, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x153, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x154, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x155, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x156, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x157, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x158, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x159, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x15a, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x15b, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x15c, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x15d, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x15e, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x15f, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x160, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x161, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x162, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x163, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x164, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x165, 0, 0, 0, 0, 0}},
    {1, 0x64, 0x40, 0, {0, 0}, 0, 0, 0, 0, {0x166, 0, 0, 0, 0, 0}},
};

u16 LookupLanguageFileId(int index) {
    u16 table[7] = {587, 590, 593, 595, 597, 599, 601};
    return table[index];
}

const char *GetText(int id) {
    if (id != 0) {
        return (const char *) GetFileString(LookupLanguageFileId(gLanguageMicAndSaveSlot.mLanguage), id);
    }
    return NULL;
}

const char *GetLanguageText(int id, int index) {
    return (const char *) GetFileString(LookupLanguageFileId(index), id);
}

void InitGameFlow(void) {
    ClearStateQueueAndFlag();
    gGameFlow.mState = 0;
    gGameFlow.mPrevState = 0;
    gGameFlow.mReenterRequested = FALSE;
}

void ClearStateQueueAndFlag(void) {
    gGameFlow.mQueueCount = 0;
    gGameFlow.mStateFlag = 0;
}

void ReenterState(void) {
    GameFlow *flow = &gGameFlow;
    StateFunc stateFunc;

    stateFunc = gStateLeaveFuncs[flow->mState];
    if (stateFunc != NULL) {
        stateFunc();
    }
    stateFunc = gStateEnterFuncs[flow->mState];
    if (stateFunc != NULL) {
        stateFunc();
    }
}

void PushState(int state) {
    GameFlow *flow = &gGameFlow;
    u32 i;

    if (flow->mQueueCount >= 25) {
        OS_Terminate();
    }
    for (i = flow->mQueueCount; i != 0; i--) {
        flow->mQueue[i] = flow->mQueue[i - 1];
    }
    flow->mQueue[0] = state;
    flow->mQueueCount++;
}

void PopState(void) {
    PopStateEx(0);
}

void PopStateEx(u32 flag) {
    GameFlow *flow = &gGameFlow;
    u32 i;

    if (flow->mQueueCount == 0) {
        OS_Terminate();
    }
    flow->mNextState = flow->mQueue[0];
    flow->mStateFlag = 0;
    if (flow->mQueueCount > 1) {
        for (i = 0; i < flow->mQueueCount - 1; i++) {
            flow->mQueue[i] = flow->mQueue[i + 1];
        }
    }
    flow->mQueueCount--;
    flow->mReenterRequested = flag;
}

u32 GetState(void) {
    return gGameFlow.mState;
}

u32 GetNextState(void) {
    return gGameFlow.mNextState;
}

void SetFlowValue(u32 index, u32 value) {
    GameFlow *flow = &gGameFlow;

    if (index >= FLOW_VALUE_COUNT) {
        OS_Terminate();
    }
    flow->mValues[index] = value;
}

u32 GetFlowValue(u32 index) {
    GameFlow *flow = &gGameFlow;

    if (index >= FLOW_VALUE_COUNT) {
        OS_Terminate();
    }
    return flow->mValues[index];
}

void SetStateFlag(s32 value) {
    gGameFlow.mStateFlag = value;
}

s32 GetStateFlag(void) {
    return gGameFlow.mStateFlag;
}

// Saves the display setup and button flags, then starts the prompt screen: returns 0 when there is nothing to show.
BOOL OpenPromptScreen(int *outOtherLayer, int *outButtonLayer) {
    PromptScreen *st;
    u32 i;

    if (gSystemState.mImageIds[0] != IMAGE_ID_NONE || (gSystemState.mFlags & POOL_FLAG)) {
        st = &gPromptScreen;
        SetFaded(3);
        if (!(gSystemState.mFlags & TOUCH_SAMPLING)) {
            st->mTouchSamplingWasOn = FALSE;
            st->mSavedTouchEnabled = gSystemState.mTouchEnabled;
            st->mSavedTouchDown = gSystemState.mTouchDown;
            st->mSavedTouchReleased = gSystemState.mTouchReleased;
            st->mSavedTouchPressed = gSystemState.mTouchPressed;
            st->mSavedTouchReleaseTimer = gSystemState.mTouchReleaseTimer;
            st->mSavedUseTouchReleaseTimer = gSystemState.mUseTouchReleaseTimer;
            gSystemState.mTouchEnabled = gSystemState.mTouchDown = gSystemState.mTouchReleased =
                gSystemState.mTouchPressed = 0;
            gSystemState.mTouchReleaseTimer = 0;
            gSystemState.mUseTouchReleaseTimer = TRUE;
            gSystemState.mFlags |= TOUCH_SAMPLING;
        } else {
            st->mTouchSamplingWasOn = TRUE;
        }
        st->mSavedWindowBits = gSystemState.mWindowBits;
        st->mSavedSubWindowBits = gSystemState.mSubWindowBits;
        st->mSavedSubColor0 = *(vu16 *) 0x05000400;
        st->mSavedSubColor1 = *(vu16 *) 0x05000402;
        gSystemState.mSubWindowBits = 0;
        gSystemState.mWindowBits = gSystemState.mSubWindowBits;
        st->mSavedBg3X = gSystemState.mBg3X;
        st->mSavedBg3Y = gSystemState.mBg3Y;
        st->mSavedSubBg3X = gSystemState.mSubBg3X;
        st->mSavedSubBg3Y = gSystemState.mSubBg3Y;
        gSystemState.mSubBg3Y = 0;
        gSystemState.mSubBg3X = 0;
        gSystemState.mBg3Y = 0;
        gSystemState.mBg3X = 0;
        st->mSavedSubReg1050 = *(vu16 *) 0x04001050;
        st->mSavedSubReg1052 = *(vu16 *) 0x04001052;
        for (i = 0; i < 2; i++) {
            st->mSavedImageIds[i] = gSystemState.mImageIds[i];
        }
        if (st->mSavedImageIds[0] != IMAGE_ID_NONE || st->mSavedImageIds[1] != IMAGE_ID_NONE) {
            if (st->mSavedImageIds[0] != IMAGE_ID_NONE) {
                u16 layer1Width = GetLayerWidth(1);
                if (layer1Width == 0x80) {
                    OS_Terminate();
                }
                LoadImageEx(layer1Width == 0x100 ? 0x10d3 : 0x10d4, 1, 0, 2);
            }
            if (st->mSavedImageIds[1] != IMAGE_ID_NONE) {
                u16 layer2Width = GetLayerWidth(2);
                if (layer2Width == 0x80) {
                    OS_Terminate();
                }
                LoadImageEx(layer2Width == 0x100 ? 0x10d3 : 0x10d4, 2, 0, 2);
            }
        }
        SetFog(0, 0, 0);
        if (IsLcdSwapped() == 0) {
            if (outOtherLayer != NULL) {
                *outOtherLayer = 2;
            }
            if (outButtonLayer != NULL) {
                *outButtonLayer = 1;
            }
        } else {
            if (outOtherLayer != NULL) {
                *outOtherLayer = 1;
            }
            if (outButtonLayer != NULL) {
                *outButtonLayer = 2;
            }
        }
        st->mReleasedButtonId = 0;
        st->mState = PROMPT_SCREEN_STATE_SLIDE_IN;
        st->mFirstButtonX = 0x18000;
        st->mSecondButtonX = 0x20000;
        st->mTextY = -0x8000;
        *(vu16 *) 0x04001050 = 0;
        *(vu16 *) 0x04001052 = 0;
        gGameWork.mButtonsEnabled = TRUE;
        return TRUE;
    }
    return FALSE;
}

// Restores what OpenPromptScreen saved.
void ClosePromptScreen(void) {
    PromptScreen *st = &gPromptScreen;

    SetFaded(3);
    if (st->mSavedImageIds[0] != IMAGE_ID_NONE || st->mSavedImageIds[1] != IMAGE_ID_NONE) {
        if (st->mSavedImageIds[0] == st->mSavedImageIds[1]) {
            LoadImageEx(st->mSavedImageIds[0], 3, 0, 2);
        } else {
            if (st->mSavedImageIds[0] != IMAGE_ID_NONE) {
                LoadImageEx(st->mSavedImageIds[0], 1, 0, 2);
            }
            if (st->mSavedImageIds[1] != IMAGE_ID_NONE) {
                LoadImageEx(st->mSavedImageIds[1], 2, 0, 2);
            }
        }
    }
    gSystemState.mBg3X = st->mSavedBg3X;
    gSystemState.mBg3Y = st->mSavedBg3Y;
    gSystemState.mSubBg3X = st->mSavedSubBg3X;
    gSystemState.mSubBg3Y = st->mSavedSubBg3Y;
    gSystemState.mWindowBits = st->mSavedWindowBits;
    gSystemState.mSubWindowBits = st->mSavedSubWindowBits;
    *(vu16 *) 0x05000400 = st->mSavedSubColor0;
    *(vu16 *) 0x05000402 = st->mSavedSubColor1;
    *(vu16 *) 0x04001050 = st->mSavedSubReg1050;
    *(vu16 *) 0x04001052 = st->mSavedSubReg1052;
    if (st->mTouchSamplingWasOn == FALSE) {
        gSystemState.mTouchEnabled = st->mSavedTouchEnabled;
        gSystemState.mTouchDown = st->mSavedTouchDown;
        gSystemState.mTouchReleased = st->mSavedTouchReleased;
        gSystemState.mTouchPressed = st->mSavedTouchPressed;
        gSystemState.mTouchReleaseTimer = st->mSavedTouchReleaseTimer;
        gSystemState.mUseTouchReleaseTimer = st->mSavedUseTouchReleaseTimer;
        gSystemState.mFlags &= ~TOUCH_SAMPLING;
    }
}

// Draws the prompt screen: the backdrop tiles, the text and the two buttons. In PROMPT_SCREEN_STATE_IN_PLACE the
// buttons are also added to the frame's touch buttons.
void DrawPromptScreen(void) {
    int i;
    int flag;
    int layer;

    if (gPromptScreen.mState == PROMPT_SCREEN_STATE_IN_PLACE) {
        flag = TRUE;
    } else {
        flag = FALSE;
    }
    if (gSystemState.mImageIds[0] == IMAGE_ID_NONE) {
        for (i = 0; (u32) i < 12; i++) {
            DrawSprite(0x8011ea + i, (i & 3) << 6, (u32) i / 4 << 6, 250, 1);
        }
    }
    if (gPromptScreen.mSavedImageIds[1] == IMAGE_ID_NONE) {
        for (i = 0; (u32) i < 12; i++) {
            DrawSprite(0x11ea + i, (i & 3) << 6, (u32) i / 4 << 6, 250, 2);
        }
    }
    layer = IsLcdSwapped() != 0 ? 1 : 2;
    DrawText(128, 96, gFont0751, GetText(36), 2, 200, 16, layer);
    DrawSprite(0xe22, 47, (gPromptScreen.mTextY >> 8) + 17, 140, IsLcdSwapped() != 0 ? 2 : 1);
    layer = IsLcdSwapped() != 0 ? 2 : 1;
    DrawText(47, (gPromptScreen.mTextY >> 8) + 17, gFont02f6, GetText(36), 0, 200, 16, layer);
    DrawButtonEx((gPromptScreen.mFirstButtonX >> 8) + 128, 82, 0, 0, 140, PROMPT_SCREEN_BUTTON_FIRST, 0xdda,
                 GetText(37), gFont02f6, 2, 0, 0, flag, 0, 0, 0);
    DrawButtonEx((gPromptScreen.mSecondButtonX >> 8) + 128, 122, 0, 0, 140, PROMPT_SCREEN_BUTTON_SECOND, 0xdda,
                 GetText(38), gFont02f6, 2, 0, 0, flag, 0, 0, 0);
}

// Runs the prompt screen while the track volume fades down; key bit 3 ends it without a button once both screens are
// clear and the tracker's global fade is none. The second button also clears gGameWork.mNodeState, releases the mic,
// runs RunSaveScreen(0) and requests state 1.
void RunPromptScreen(void) {
    int result;
    int done = FALSE;
    int running = TRUE;

    if (OpenPromptScreen(&result, NULL) == TRUE) {
        StopAllWaves();
        StartVolumeFade(VOLUME_FADE_DOWN);
        do {
            if (IsFadeState(3, FADE_STATE_CLEAR) == TRUE &&
                gTrackerPlayer.mGlobalFadeState == TRACKER_GLOBAL_FADE_NONE && (gSystemState.mKeysPressed & 8)) {
                running = FALSE;
            }
            switch (gPromptScreen.mState) {
                case PROMPT_SCREEN_STATE_SLIDE_IN: {
                    s32 slidePosition = gPromptScreen.mFirstButtonX - 0x1e00;
                    if (slidePosition < 0) {
                        slidePosition = 0;
                    }
                    gPromptScreen.mFirstButtonX = slidePosition;
                    slidePosition = gPromptScreen.mSecondButtonX - 0x1e00;
                    if (slidePosition < 0) {
                        slidePosition = 0;
                    }
                    gPromptScreen.mSecondButtonX = slidePosition;
                    slidePosition = gPromptScreen.mTextY + 0x780;
                    if (slidePosition >= 0) {
                        slidePosition = 0;
                    }
                    gPromptScreen.mTextY = slidePosition;
                    if (gPromptScreen.mFirstButtonX == 0 && gPromptScreen.mSecondButtonX == 0 && slidePosition == 0) {
                        gPromptScreen.mState = PROMPT_SCREEN_STATE_IN_PLACE;
                    }
                    break;
                }
                case PROMPT_SCREEN_STATE_SLIDE_OUT: {
                    s32 slideOutPosition = gPromptScreen.mFirstButtonX - 0x1e00;
                    s32 textSlideOutPosition;
                    if (slideOutPosition < -0x18000) {
                        slideOutPosition = -0x18000;
                    }
                    gPromptScreen.mFirstButtonX = slideOutPosition;
                    if (slideOutPosition <= -0x8000) {
                        slideOutPosition = gPromptScreen.mSecondButtonX - 0x1e00;
                        if (slideOutPosition < -0x18000) {
                            slideOutPosition = -0x18000;
                        }
                        gPromptScreen.mSecondButtonX = slideOutPosition;
                    }
                    textSlideOutPosition = gPromptScreen.mTextY - 0x780;
                    if (textSlideOutPosition < -0x4000) {
                        textSlideOutPosition = -0x4000;
                    }
                    gPromptScreen.mTextY = textSlideOutPosition;
                    if (gPromptScreen.mFirstButtonX == -0x18000 && gPromptScreen.mSecondButtonX == -0x18000 &&
                        textSlideOutPosition == -0x4000) {
                        done = TRUE;
                    }
                    break;
                }
            }
            DrawPromptScreen();
            if (TestButton(TOUCH_RELEASED, PROMPT_SCREEN_BUTTON_FIRST)) {
                gPromptScreen.mState = PROMPT_SCREEN_STATE_SLIDE_OUT;
                gPromptScreen.mReleasedButtonId = PROMPT_SCREEN_BUTTON_FIRST;
            }
            if (TestButton(TOUCH_RELEASED, PROMPT_SCREEN_BUTTON_SECOND)) {
                gPromptScreen.mState = PROMPT_SCREEN_STATE_SLIDE_OUT;
                gPromptScreen.mReleasedButtonId = PROMPT_SCREEN_BUTTON_SECOND;
            }
            if (gPromptScreen.mReleasedButtonId != 0 && done != 0) {
                switch (gPromptScreen.mReleasedButtonId) {
                    case PROMPT_SCREEN_BUTTON_FIRST:
                        running = FALSE;
                        break;
                    case PROMPT_SCREEN_BUTTON_SECOND:
                        running = FALSE;
                        gGameWork.mNodeState = running;
                        ReleaseMic();
                        RunSaveScreen(running);
                        PushState(GAME_STATE_TITLE_SCREEN);
                        PopState();
                        break;
                }
            }
            UpdateSoundCtl();
            UpdateSystemAndWait();
        } while (running == TRUE);
        StartVolumeFade(VOLUME_FADE_UP);
        ClosePromptScreen();
    }
}

// One frame of the save screen (RunSaveScreen): a 4 x 3 sprite grid on layer 1 while gSystemState.mImageIds[0] is
// IMAGE_ID_NONE and on layer 2 while gPromptScreen.mSavedImageIds[1] is, then the status message at (128, 90) on layer
// 2 while the LCDs are swapped, else layer 1.
void DrawSaveScreen(void) {
    int i;
    int layer;
    int id = gSystemState.mSaveLastField + 4 + gLanguageMicAndSaveSlot.mLanguage * 10;

    if (gSystemState.mImageIds[0] == IMAGE_ID_NONE) {
        for (i = 0; (u32) i < 12; i++) {
            DrawSprite(0x8011ea + i, (i & 3) << 6, (u32) i / 4 << 6, 250, 1);
        }
    }
    if (gPromptScreen.mSavedImageIds[1] == IMAGE_ID_NONE) {
        for (i = 0; (u32) i < 12; i++) {
            DrawSprite(0x11ea + i, (i & 3) << 6, (u32) i / 4 << 6, 250, 2);
        }
    }
    layer = IsLcdSwapped() != 0 ? 2 : 1;
    DrawText(128, 90, gFont0751, (const char *) GetFileString(SAVE_BLOCK_ID, id + 6), 2, 200, 16, layer);
}

// Like ResetAndSetupGraphics minus images, touch reset and pool release; layer 2 is mode 2; pool if texVramSizeKb != 0.
void ResetAndSetupLayers(int texVramSizeKb, int layer1Mode, int lcdSwap) {
    SetFaded(3);
    UpdateSystemAndWait();
    ResetKeys();
    ResetVramBanks();
    ReleaseTextureLayers();
    SetLcdSwap(lcdSwap);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, layer1Mode, 1);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 2, 2);
    if (texVramSizeKb != 0) {
        InitGxPool(0x1c7, 0x1c6, texVramSizeKb, 16);
        SetupGxDisplay();
    }
}

// Sets both screens faded, zeroes screen registers, clears the object and animation slots, frees the gx pool if set.
void ResetScreenObjAndAnimSlots(void) {
    SetFaded(3);
    UpdateSystemAndWait();
    *(vu16 *) 0x04001050 = 0;
    *(vu16 *) 0x04000050 = 0;
    ClearObjSlots();
    ClearAnimSlots();
    if (gSystemState.mFlags & POOL_FLAG) {
        ReleaseGxPool();
    }
    gGameWork.mButtonsEnabled = TRUE;
}

void StartPrompt(int prompt, int nextState) {
    if (prompt >= 0x49) {
        OS_Terminate();
    }
    SetFlowValue(FLOW_VALUE_PROMPT, prompt);
    StartPromptAtLine(sPrompts[prompt].mLineId, nextState);
}

void StartPromptAtLine(int lineId, int nextState) {
    SetFlowValue(FLOW_VALUE_LINE_ID, lineId);
    SetFlowValue(FLOW_VALUE_NEXT_STATE, nextState);
    PushState(GAME_STATE_PROMPT);
    PopState();
}

void InitSoundCtl(u32 track, s32 volume) {
    SoundCtl *ctl = &gSoundCtl;

    if (track >= 9) {
        OS_Terminate();
    }
    gTrackerPlayer.mTimerFlags |= TRACKER_TIMER_AUTO_FINE;
    ctl->mNextTrack = 0;
    ctl->mTrack = 0;
    ctl->mNextVolume = volume;
    ctl->mTargetVolume = volume;
    ctl->mVolumeFadeState = VOLUME_FADE_NONE;
    ctl->mDelayTimer = 0;
    ctl->mNextTrack = track;
    UpdateSoundCtl();
}

void UpdateSoundCtl(void) {
    SoundCtl *ctl = &gSoundCtl;
    u8 volume;

    if (gTrackerPlayer.mGlobalFadeState != TRACKER_GLOBAL_FADE_NONE) {
        return;
    }
    volume = gTrackerPlayer.mPlaying == 1 ? GetGlobalVolume() : ctl->mTargetVolume;
    if (gTrackerPlayer.mPlaying == 0 && ctl->mTrack != 0) {
        ctl->mTrack = 0;
    }
    switch (ctl->mVolumeFadeState) {
        case VOLUME_FADE_DOWN:
            if (volume != 0) {
                SetGlobalVolume(volume - 1, 0);
            } else {
                ctl->mVolumeFadeState = VOLUME_FADE_NONE;
            }
            break;
        case VOLUME_FADE_DOWN_TO_TARGET:
            if (volume > ctl->mTargetVolume) {
                SetGlobalVolume(volume - 1, 0);
            } else {
                ctl->mVolumeFadeState = VOLUME_FADE_NONE;
            }
            break;
        case VOLUME_FADE_UP:
            if (volume < ctl->mTargetVolume) {
                SetGlobalVolume(volume + 1, 0);
            } else {
                ctl->mVolumeFadeState = VOLUME_FADE_NONE;
            }
            break;
    }
    if (ctl->mDelayTimer != 0) {
        ctl->mDelayTimer--;
        if (ctl->mDelayTimer == 0) {
            RequestTrack(ctl->mDelayedTrack, ctl->mDelayedVolume);
        }
    }
    if (ctl->mNextTrack != ctl->mTrack) {
        ctl->mVolumeFadeState = VOLUME_FADE_NONE;
        ctl->mTargetVolume = ctl->mNextVolume;
        ctl->mTrack = ctl->mNextTrack;
        if (ctl->mTrack >= SOUND_CTL_TRACK_COUNT) {
            OS_Terminate();
        }
        if (ctl->mTrack == 0) {
            ReleaseTrack(1);
            return;
        }
        {
            static const u16 ids[SOUND_CTL_TRACK_COUNT] = {0, 362, 49, 364, 363, 216, 92, 228, 227};
            PlayTrack(ids[ctl->mTrack], 0x10d7, ctl->mTargetVolume, 0, 1, 0);
        }
    }
}

void RequestTrack(u32 track, int volume) {
    SoundCtl *ctl = &gSoundCtl;

    if (track >= SOUND_CTL_TRACK_COUNT) {
        OS_Terminate();
    }
    ctl->mDelayTimer = 0;
    ctl->mNextTrack = track;
    ctl->mNextVolume = volume;
}

void RequestTrackDelayed(u32 track, int volume, int delay) {
    SoundCtl *ctl = &gSoundCtl;

    if (track >= SOUND_CTL_TRACK_COUNT) {
        OS_Terminate();
    }
    ctl->mDelayTimer = delay;
    ctl->mDelayedTrack = track;
    ctl->mDelayedVolume = volume;
}

void StartVolumeFade(u32 fade) {
    SoundCtl *ctl = &gSoundCtl;

    if (fade >= 4) {
        OS_Terminate();
    }
    ctl->mVolumeFadeState = fade;
    if (fade == VOLUME_FADE_DOWN_TO_TARGET) {
        ctl->mTargetVolume = 0x40;
    }
}

void PlaySeEx(u32 index, u16 volume, int scale, int gap, u32 gapRandom) {
    SeEntry *entry;
    u32 pick;
    u16 id;

    if (index == 0 || index >= SE_COUNT) {
        OS_Terminate();
    }
    entry = (SeEntry *) &gSeEntries[index];
    pick = NextRandom() % entry->mIdCount;
    if (pick >= 6) {
        OS_Terminate();
    }
    id = entry->mIds[pick];
    if (id != 0 && entry->mCallsSincePlay >= entry->mCurrentGap) {
        PlayWave(id, volume, 0, entry->mPan, 0xffff, 0);
        if (scale != 0x100) {
            ScaleWaveTimer(id, scale);
        }
        entry->mCallsSincePlay = 0;
        entry->mCurrentGap = gap;
        if (entry->mGapRandom != 0) {
            entry->mCurrentGap += NextRandom() % gapRandom;
        }
    } else {
        entry->mCallsSincePlay++;
    }
}

void PlaySe(u32 index) {
    SeEntry *entry;

    if (index == 0 || index >= SE_COUNT) {
        OS_Terminate();
    }
    entry = (SeEntry *) &gSeEntries[index];
    PlaySeEx(index, entry->mVolume, 0x100, entry->mGap, entry->mGapRandom);
}

void PlayObjectSe(void *obj) {
    SeOwner *owner = obj;
    u32 index = owner->mSeIndex;
    SeEntry *entry;

    if (index != 0) {
        if (index == 0 || index >= SE_COUNT) {
            OS_Terminate();
        }
        entry = (SeEntry *) &gSeEntries[index];
        if (entry->mKeepAlive == 1) {
            PlayWaveKeepAlive(entry->mIds[0], entry->mVolume, 1, entry->mPan, 0xffff, 0);
            return;
        }
        PlaySe(index);
        owner->mSeIndex = 0;
    }
}

#define STAGE_UNIT 51200

// Save store status callback: shows the status message of file SAVE_BLOCK_ID once per status above the last shown.
void ShowSaveStatusMessage(u32 status) {
    u32 state;
    u32 lang10;
    u32 base;
    u32 id;

    if (status > gSystemState.mSaveStatus) {
        GetFileValue(SAVE_BLOCK_ID, 0x1c9);
        state = status;
        lang10 = gLanguageMicAndSaveSlot.mLanguage * 10;
        id = gSystemState.mSaveLastField + 4 + lang10;
        base = gSystemState.mSaveLastField + 9;
        WaitForSaveCallbackScreen(0);
        if (status != 2) {
            gSystemState.mSaveStatusStartFrame = gSystemState.mElapsedFrames;
            SetFaded(3);
            SetLcdSwap(1);
            ReleaseTextureLayers();
            ReleaseGxPool();
            FreeVramBanks(VRAM_USE_IMAGE_LAYER2);
            FreeVramBanks(VRAM_USE_IMAGE_LAYER1);
            LoadImage(0xdaa, 3);
            SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 2, 2);
        }
        switch (status) {
            case 1:
            case 2:
                id += 1;
                state = 1;
                break;
            case 5:
                gSystemState.mOamSpinFlags |= 2;
                gSystemState.mSaveWaitFrameCount = 0x78;
                id += 4;
                break;
            case 3:
                id += 2;
                break;
            case 4:
                id += 3;
                break;
            case 6:
                id += 6;
                break;
            case 10:
                break;
        }
        DrawText(0x80, 0x60, gFont0a91, (const char *) GetFileString(SAVE_BLOCK_ID, id), 2, 0xfa, 0x10, 2);
        if (status == 2) {
            DrawText(0x80, 0x88, gFont0a91, (const char *) GetFileString(SAVE_BLOCK_ID, base + lang10), 2, 0xfa, 0x10,
                     2);
        }
        UpdateSystemAndWait();
        gSystemState.mFlags |= 0x80000;
        FadeClearAndWait(3);
        gSystemState.mSaveStatus = state;
    }
}

BOOL ReadSaveSlot(u32 slot) {
    int ok = FALSE;
    SaveRecord *rec = AllocSaveRecord();
    GameWork *work = &gGameWork;
    int i;
    int stageIndex;
    int textValue;
    StageRec *stage;

    ReadSaveBlock(slot, rec, SAVE_BLOCK_ID);
    if (rec->mWritten == 1) {
        ok = TRUE;
        work->mReachedNodeIndex = rec->mReachedNodeIndex;
        work->mLastNodeDone = rec->mLastNodeDone;
        work->mProgressState = rec->mProgressState;
        work->mButton0aDrawState = rec->mButton0aDrawState;
        work->mButton0cDrawState = rec->mButton0cDrawState;
        work->mButton0dDrawState = rec->mButton0dDrawState;
        work->mUnk_a56f = rec->mUnk_38;
        textValue = rec->mTextImageIndex;
        if (textValue == 99) {
            textValue = -1;
        }
        work->mTextImageIndex = textValue;
        textValue = rec->mTextId;
        if (textValue == 999) {
            textValue = -1;
        }
        work->mTextId = textValue;
        SetTextAndImage(work->mTextId, work->mTextImageIndex, 480);
        gModeInfo.mBestScores[0] = rec->mBestScore0;
        gModeInfo.mBestScores[1] = rec->mBestScore1;
        gModeInfo.mBestScores[2] = rec->mBestScore2;
        gModeInfo.mBestScores[3] = rec->mBestScore3;
        gModeInfo.mBestScores[4] = rec->mBestScore4;
        gGameWork.mStageCount = 0;
        for (i = 0; i < STAGE_MAX; i++) {
            if (rec->mStageWritten[i] == 1) {
                stage = &gStages[AddStage(STAGE_LIST_RECS, i)];
                stage->mStoredOffsetX = (rec->mStoredOffsetXStageUnits[i] - 0x100) * STAGE_UNIT;
                stage->mNoStoredOffset = 0;
                stage->mStoredOffsetZ = (rec->mStoredOffsetZStageUnits[i] - 0x100) * STAGE_UNIT;
                stage->mInfo.mPercent = rec->mPercent[i];
                stage->mInfo.mValue = rec->mValue[i];
                stage->mInfo.mGrade = rec->mGrade[i];
                stage->mInfo.mTableEntryIds[0] =
                    rec->mTableEntryHandle0[i] == 0 ? -1 : GetTableEntryValue(rec->mTableEntryHandle0[i] - 1, 2);
                stage->mInfo.mTableEntryIds[1] =
                    rec->mTableEntryHandle1[i] == 0 ? -1 : GetTableEntryValue(rec->mTableEntryHandle1[i] - 1, 2);
                stage->mInfo.mTableEntryIds[2] =
                    rec->mTableEntryHandle2[i] == 0 ? -1 : GetTableEntryValue(rec->mTableEntryHandle2[i] - 1, 2);
                stage->mInfo.mTableEntryIds[3] =
                    rec->mTableEntryHandle3[i] == 0 ? -1 : GetTableEntryValue(rec->mTableEntryHandle3[i] - 1, 2);
                stage->mInfo.mTableEntryIds[4] =
                    rec->mTableEntryHandle4[i] == 0 ? -1 : GetTableEntryValue(rec->mTableEntryHandle4[i] - 1, 2);
            }
        }
        for (i = 0; i < 3; i++) {
            u8 slotStage = rec->mSlotStageIdHandles[i];
            if (slotStage != 0) {
                u8 stageId = slotStage - 1;
                if (stageId >= STAGE_MAX) {
                    OS_Terminate();
                }
                stageIndex = FindStage(STAGE_LIST_RECS, stageId);
                if (stageIndex == -1) {
                    OS_Terminate();
                }
                SetSlotStage(i, stageIndex);
            } else {
                SetSlotStage(i, -1);
            }
        }
    }
    FreeSaveRecord(&rec);
    return ok;
}

void WriteSaveSlot(u32 slot) {
    SaveRecord *rec = AllocSaveRecord();
    GameWork *work = &gGameWork;
    int i;
    int value;
    StageRec *stage;

    StoreLanguageAndMic(rec);
    rec->mWritten = 1;
    rec->mReachedNodeIndex = gGameWork.mReachedNodeIndex;
    rec->mLastNodeDone = gGameWork.mLastNodeDone;
    rec->mProgressState = gGameWork.mProgressState;
    rec->mButton0aDrawState = gGameWork.mButton0aDrawState;
    rec->mButton0cDrawState = gGameWork.mButton0cDrawState;
    rec->mButton0dDrawState = gGameWork.mButton0dDrawState;
    rec->mUnk_38 = gGameWork.mUnk_a56f;
    if (gGameWork.mTextId == -1) {
        value = work->mSavedTextId;
        if (value == -1) {
            value = 999;
        }
        rec->mTextId = value;
        value = work->mSavedTextImageIndex;
        if (value == -1) {
            value = 99;
        }
        rec->mTextImageIndex = value;
    } else {
        value = work->mTextId;
        if (value == -1) {
            value = 999;
        }
        rec->mTextId = value;
        value = work->mTextImageIndex;
        if (value == -1) {
            value = 99;
        }
        rec->mTextImageIndex = value;
    }
    rec->mBestScore0 = gModeInfo.mBestScores[0];
    rec->mBestScore1 = gModeInfo.mBestScores[1];
    rec->mBestScore2 = gModeInfo.mBestScores[2];
    rec->mBestScore3 = gModeInfo.mBestScores[3];
    rec->mBestScore4 = gModeInfo.mBestScores[4];
    for (i = 0; i < 3; i++) {
        u8 slotStage = 0;
        stage = GetSlotStage(i);
        if (stage != NULL) {
            slotStage = stage->mInfo.mStageId;
            if (slotStage >= STAGE_MAX) {
                OS_Terminate();
            }
            slotStage = slotStage + 1;
        }
        rec->mSlotStageIdHandles[i] = slotStage;
    }
    for (i = 0; i < STAGE_MAX; i++) {
        rec->mStageWritten[i] = 0;
    }
    rec->mStageCount = gGameWork.mStageCount;
    for (i = 0; i < gGameWork.mStageCount; i++) {
        u8 id;
        stage = &gStages[i];
        id = stage->mInfo.mStageId;
        if (id >= STAGE_MAX) {
            OS_Terminate();
        }
        if (rec->mStageWritten[id] == 1) {
            OS_Terminate();
        }
        rec->mStageWritten[id] = 1;
        value = stage->mStoredOffsetX / STAGE_UNIT;
        if (value <= -0x100 || value >= 0x100) {
            OS_Terminate();
        }
        rec->mStoredOffsetXStageUnits[id] = value + 0x100;
        value = stage->mStoredOffsetZ / STAGE_UNIT;
        if (value <= -0x100 || value >= 0x100) {
            OS_Terminate();
        }
        rec->mStoredOffsetZStageUnits[id] = value + 0x100;
        rec->mPercent[id] = stage->mInfo.mPercent;
        rec->mValue[id] = stage->mInfo.mValue;
        rec->mGrade[id] = stage->mInfo.mGrade;
        rec->mTableEntryHandle0[id] = FindTableEntryIndex(stage->mInfo.mTableEntryIds[0]) + 1;
        rec->mTableEntryHandle1[id] = FindTableEntryIndex(stage->mInfo.mTableEntryIds[1]) + 1;
        rec->mTableEntryHandle2[id] = FindTableEntryIndex(stage->mInfo.mTableEntryIds[2]) + 1;
        rec->mTableEntryHandle3[id] = FindTableEntryIndex(stage->mInfo.mTableEntryIds[3]) + 1;
        rec->mTableEntryHandle4[id] = FindTableEntryIndex(stage->mInfo.mTableEntryIds[4]) + 1;
    }
    WriteSaveBlock(slot, rec, SAVE_BLOCK_ID);
    FreeSaveRecord(&rec);
}

// Takes the language and mic settings from the first slot whose record holds them (mLanguageAndMic[0] == 1). If no
// slot does, sets the defaults, calls gSystemState.mSaveCallback(6) and writes them to every slot.
void ReadLanguageAndMicOrWriteDefaults(void) {
    SaveRecord *buf = AllocSaveRecord();
    int i;
    int usedDefaults = FALSE;
    for (i = 0; (u32) i < SAVE_SLOT_COUNT; i++) {
        ReadSaveBlock(i, buf, SAVE_BLOCK_ID);
        if (buf->mLanguageAndMic[0] == 1) {
            gLanguageMicAndSaveSlot.mLanguage = buf->mLanguageAndMic[1];
            gLanguageMicAndSaveSlot.mMicGain = buf->mLanguageAndMic[2];
            gLanguageMicAndSaveSlot.mMicLevel = buf->mLanguageAndMic[3];
            break;
        }
    }
    if (i == SAVE_SLOT_COUNT) {
        ResetLanguageAndMic();
        usedDefaults = TRUE;
    }
    FreeSaveRecord(&buf);
    if (usedDefaults == TRUE) {
        gSystemState.mSaveCallback(6);
        WriteLanguageAndMic();
    }
}

// Stores the language and mic settings into the record of every slot, keeping the rest of each record.
void WriteLanguageAndMic(void) {
    SaveRecord *buf = AllocSaveRecord();
    int i;
    for (i = 0; (u32) i < SAVE_SLOT_COUNT; i++) {
        ReadSaveBlock(i, buf, SAVE_BLOCK_ID);
        StoreLanguageAndMic(buf);
        WriteSaveBlock(i, buf, SAVE_BLOCK_ID);
    }
    FreeSaveRecord(&buf);
}

void ResetLanguageAndMic(void) {
    gLanguageMicAndSaveSlot.mLanguage = GetDefaultLanguage();
    gLanguageMicAndSaveSlot.mMicGain = 1;
    gLanguageMicAndSaveSlot.mMicLevel = 3;
}

void StoreLanguageAndMic(SaveRecord *rec) {
    rec->mLanguageAndMic[0] = 1;
    rec->mLanguageAndMic[1] = gLanguageMicAndSaveSlot.mLanguage;
    rec->mLanguageAndMic[2] = gLanguageMicAndSaveSlot.mMicGain;
    rec->mLanguageAndMic[3] = gLanguageMicAndSaveSlot.mMicLevel;
}

#define FONT_STRIDE 0xa
#define ENTRY_BLOCK 0x236
#define ENTRY_STRIDE 0x25

// The grade (gStateMenuCardInfo.mGrade, 0x6d bytes past gStateMenu) is written through gStateMenu's address. The
// compiler orders an out-of-bounds store after every earlier store, which gives the instruction order here.
void SetupStateMenu(void) {
    ResetKeys();
    ResetVramBanks();
    ReleaseTextureLayers();
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0, 2);
    LoadImage(0xdaa, 1);
    LoadImage(0xde7, 2);
    SetLcdSwap(1);
    RequestTrack(0, 0x80);
    gStateMenu.mUnk_00 = 0;
    gStateMenu.mDepth = 0;
    ((u8 *) &gStateMenu)[0x6d] = 1;
    gStateMenu.mCardPage = 0;
}

// Matching: in the search loops (pad bits 0x40 and 0x80) the depth is read into the block-local idx through a pointer
// cast before the step, so it is loaded again there. A plain `gStateMenu.mDepth` reuses the value the loop condition
// loaded, and the registers differ. The selection one level up is read as `*(gStateMenuSelection + i - 1)` (and
// `+ gStateMenu.mDepth - 1`), which folds the -1 into the load offset; `[i - 1]` subtracts first and adds an
// instruction.
void UpdateStateMenu(void) {
    int start;
    int i;
    int rows;
    int last;
    int k;
    int j;
    int entryOffset;
    u32 pad;
    int grade;
    if (gSystemState.mKeysPressed & 0x200) {
        gStateMenu.mCardPage = 1 - gStateMenu.mCardPage;
    }
    if (gStateMenu.mCardPage == 1) {
        DrawButtonEx(0xe9, 0x30, 0, 0, 0x8c, 0x202, 0xd7, "Card", 0, 2, 0, 0, 1, 0, 0, 0);
        if (TestButton(TOUCH_RELEASED, 0x202)) {
            memset(gStateMenuCardInfo.mTableEntryIds, -1, 10);
            PickTableEntries(&gStateMenuCardInfo);
        }
        pad = gSystemState.mKeysPressed;
        if (pad & 0x10) {
            grade = gStateMenuCardInfo.mGrade;
            if (grade != 12) {
                grade++;
            }
            gStateMenuCardInfo.mGrade = grade;
        }
        if (pad & 0x20) {
            grade = gStateMenuCardInfo.mGrade;
            if (grade != 1) {
                grade--;
            }
            gStateMenuCardInfo.mGrade = grade;
        }
        DrawFormattedTextOnLayer2(0x10, 0x10, "grade: %i", gStateMenuCardInfo.mGrade);
        for (k = 0; k < 5; k++) {
            DrawFormattedTextOnLayer2(0x10, 0x1a + k * 10, "%s",
                                      GetText(GetTableEntryValueById(gStateMenuCardInfo.mTableEntryIds[k], 3) + 0x8a));
        }
        for (k = 0; k < 5; k++) {
            DrawFormattedTextOnLayer2(0x88, 0x1a + k * 10, "%i %i",
                                      GetTableEntryValueById(gStateMenuCardInfo.mTableEntryIds[k], 4),
                                      GetTableEntryValueById(gStateMenuCardInfo.mTableEntryIds[k], 5));
        }
    } else {
        DrawButtonEx(0xe9, 0x30, 0, 0, 0x8c, 0x200, 0xd7, "Save", 0, 2, 0, 0, 1, 0, 0, 0);
        DrawButtonEx(0xe9, 0x4e, 0, 0, 0x8c, 0x201, 0xd7, "Load", 0, 2, 0, 0, 1, 0, 0, 0);
        if (TestButton(TOUCH_RELEASED, 0x200)) {
            RunSaveScreen(0);
        }
        if (TestButton(TOUCH_RELEASED, 0x201)) {
            ResetAndReadSaveSlot();
        }
        rows = 0;
        for (i = 0; i < gStateMenu.mDepth; i++) {
            DrawText(0x14 + i * 0x10, 0x1e + rows * 10, gFont0a91 + 2 * FONT_STRIDE,
                     (const char *) GetFileString(ENTRY_BLOCK, i * ENTRY_STRIDE + 2 + gStateMenuSelection[i]), 0, 0xf0,
                     0xa, 2);
            rows++;
        }
        if (gStateMenu.mDepth > 0) {
            start = *(gStateMenuSelection + i - 1);
        } else {
            start = 0;
        }
        for (j = start; j < ENTRY_STRIDE; j++) {
            if (j != start) {
                for (k = 0; k < gStateMenu.mDepth; k++) {
                    if (GetFileValueType(ENTRY_BLOCK, j + (k * ENTRY_STRIDE + 2)) != 0) {
                        break;
                    }
                }
                if (k != gStateMenu.mDepth) {
                    break;
                }
            }
            entryOffset = gStateMenu.mDepth * ENTRY_STRIDE + 2;
            if (GetFileValueType(ENTRY_BLOCK, j + entryOffset) != 0) {
                DrawText(0x14 + gStateMenu.mDepth * 0x10, 0x1e + rows * 10,
                         j != gStateMenuSelection[gStateMenu.mDepth] ? gFont0a91 + FONT_STRIDE
                                                                     : gFont0a91 + 2 * FONT_STRIDE,
                         (const char *) GetFileString(ENTRY_BLOCK, j + entryOffset), 0, 0xf0, 0xa, 2);
                last = j;
                rows++;
            }
        }
        if (gSystemState.mKeysPressed & 0x40) {
            if (gStateMenuSelection[gStateMenu.mDepth] > start) {
                do {
                    s32 *selectionToDecrement = &gStateMenuSelection[gStateMenu.mDepth];
                    s32 idx = *(s32 *) &gStateMenu.mDepth;
                    (*selectionToDecrement)--;
                    entryOffset = idx * ENTRY_STRIDE + 2;
                    if (GetFileValueType(ENTRY_BLOCK, entryOffset + *selectionToDecrement) != 0) {
                        break;
                    }
                } while (gStateMenuSelection[gStateMenu.mDepth] > start);
            }
        } else if (gSystemState.mKeysPressed & 0x80) {
            if (gStateMenuSelection[gStateMenu.mDepth] < last) {
                do {
                    s32 *selectionToIncrement = &gStateMenuSelection[gStateMenu.mDepth];
                    s32 idx = *(s32 *) &gStateMenu.mDepth;
                    (*selectionToIncrement)++;
                    entryOffset = idx * ENTRY_STRIDE + 2;
                    if (GetFileValueType(ENTRY_BLOCK, entryOffset + *selectionToIncrement) != 0) {
                        break;
                    }
                } while (gStateMenuSelection[gStateMenu.mDepth] < last);
            }
        }
        if (gSystemState.mKeysPressed & 1) {
            gStateMenu.mDepth++;
            gStateMenuSelection[gStateMenu.mDepth] = *(gStateMenuSelection + gStateMenu.mDepth - 1);
            entryOffset = gStateMenu.mDepth * ENTRY_STRIDE + 2 + gStateMenuSelection[gStateMenu.mDepth];
            if ((u32) (GetFileValueType(ENTRY_BLOCK, entryOffset) - 2) <= 1) {
                int fileValue = GetFileValue(ENTRY_BLOCK, entryOffset);
                if (fileValue < 100) {
                    gGameWork.mMapIndex = fileValue - 1;
                    gGameWork.mSelectedStageIndex = -1;
                    gModeInfo.mMode = MODE_MAP_OBJECT;
                    PushState(GAME_STATE_MAP_OBJECT_MODE);
                    PopState();
                } else if (fileValue < 200) {
                    PushState(GAME_STATE_THREE_IN_ROW);
                    PopState();
                } else if (fileValue < 300) {
                    PushState(GAME_STATE_MAP_MENU);
                    PopState();
                } else if (fileValue < 400) {
                    gStateMenu.mDepth = 0;
                } else if (fileValue < 500) {
                    PushState(GAME_STATE_STAGE_MAP);
                    PopState();
                } else if (fileValue < 600) {
                    gStateMenu.mDepth = 0;
                } else if (fileValue < 700) {
                    PushState(GAME_STATE_LANG_MENU);
                    PopState();
                } else if (fileValue < 800) {
                    gModeInfo.mMode = MODE_SCENE;
                    PushState(GAME_STATE_SCENE);
                    PopState();
                } else if (fileValue < 900) {
                    gModeInfo.mMode = MODE_PARTICLE_GAME;
                    PushState(GAME_STATE_PARTICLE_GAME);
                    PopState();
                } else if (fileValue < 1000) {
                    PushState(GAME_STATE_BATTLE_SCREEN);
                    PopState();
                } else if (fileValue < 1100) {
                    gModeInfo.mMode = MODE_FIELD;
                    PushState(GAME_STATE_FIELD);
                    PopState();
                } else if (fileValue < 1200) {
                    PushState(GAME_STATE_TITLE_SCREEN);
                    PopState();
                } else if (fileValue < 1300) {
                    gModeInfo.mMode = MODE_FALLING_BLOCKS;
                    PushState(GAME_STATE_FALLING_BLOCKS);
                    PopState();
                } else if (fileValue < 1400) {
                    PushState(GAME_STATE_SHARED_MODEL_VIEWER);
                    PopState();
                } else if (fileValue < 1500) {
                    PushState(GAME_STATE_BATTLE_MODEL_VIEWER);
                    PopState();
                } else if (fileValue < 1600) {
                    PushState(GAME_STATE_SPHERE_MODEL);
                    PopState();
                }
            }
        } else if (gSystemState.mKeysPressed & 2) {
            if (gStateMenu.mDepth > 0) {
                gStateMenu.mDepth--;
            }
        }
    }
}

void LeaveStateMenu(void) {
    ResetScreenObjAndAnimSlots();
    ResetVramBanks();
}

void SetupSphereModel(void) {
    ResetAndSetupGraphics(0, 0xdaa, 0xdaa, 0x100, 0x10, 0x82, 2);
    SetupGxDisplay();
    gSphereModel.mSphereIndex = 0;
    gSphereModel.mAngle = 0x8000;
    gSphereModel.mSignalToggle = 0;
    InitModel(&gSphereModel.mModel, 0, 0, 0, gStageSphereModelScripts[gSphereModel.mSphereIndex]);
}

void UpdateSphereModel(void) {
    int idx;
    DrawFormattedTextOnLayer1(8, 0xb2, "sphere_%.2d.imd", gSphereModel.mSphereIndex);
    if (gSystemState.mKeysDown & 8) {
        gSphereModel.mModel.mId = gSphereModel.mSphereIndex * 6 + 0xfdb;
    } else {
        gSphereModel.mModel.mId = gSphereModel.mSphereIndex * 6 + 0xfd8;
    }
    UpdateAndDrawModelOrtho(&gSphereModel.mModel, 0x80, 0x60, 0x80 << 10, gSphereModel.mAngle, 0);
    PlayObjectSe(&gSphereModel.mModel);
    if (gSystemState.mKeysDown & 0x20) {
        gSphereModel.mAngle -= 0x100;
    } else if (gSystemState.mKeysDown & 0x10) {
        gSphereModel.mAngle += 0x100;
    }
    if ((gSystemState.mKeysPressed & 1) || (gSystemState.mKeysPressed & 2) || (gSystemState.mKeysPressed & 0x400) ||
        (gSystemState.mKeysPressed & 0x800)) {
        gSphereModel.mModel.mSignals |= gSphereModel.mSignalToggle != 0 ? 2 : 1;
        gSphereModel.mSignalToggle = gSphereModel.mSignalToggle == 0 ? 1 : 0;
    }
    if (gSystemState.mKeysPressed & 0x200) {
        idx = gSphereModel.mSphereIndex - 1;
        if (idx < 0) {
            idx = 0;
        }
        gSphereModel.mSphereIndex = idx;
        gSphereModel.mAngle = 0x8000;
        gSphereModel.mSignalToggle = 0;
        InitModel(&gSphereModel.mModel, 0, 0, 0, gStageSphereModelScripts[idx]);
    } else if (gSystemState.mKeysPressed & 0x100) {
        idx = gSphereModel.mSphereIndex + 1;
        if (idx >= 0x26) {
            idx = 0x26;
        }
        gSphereModel.mSphereIndex = idx;
        gSphereModel.mAngle = 0x8000;
        gSphereModel.mSignalToggle = 0;
        InitModel(&gSphereModel.mModel, 0, 0, 0, gStageSphereModelScripts[idx]);
    }
}

void LeaveSphereModel(void) {
    ResetScreenObjAndAnimSlots();
}
