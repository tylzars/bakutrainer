#include <nitro/os.h>

#define OS_ARENA_INFO_BASE 0x27ffda0

typedef struct {
    BOOL initialized;
    BOOL exArena;
} ArenaState;

static ArenaState sArenaState;

// Fills in the arena bounds on the first call only; the extra main memory arena starts out empty.
void OS_InitArena(void) {
    if (sArenaState.initialized) {
        return;
    }
    sArenaState.initialized = TRUE;
    OS_SetArenaHi(MEM_REGION_MAIN_RAM, OS_GetInitArenaHi(MEM_REGION_MAIN_RAM));
    OS_SetArenaLo(MEM_REGION_MAIN_RAM, OS_GetInitArenaLo(MEM_REGION_MAIN_RAM));
    OS_SetArenaLo(MEM_REGION_MAIN_RAM_EXTRA, NULL);
    OS_SetArenaHi(MEM_REGION_MAIN_RAM_EXTRA, NULL);
    OS_SetArenaHi(MEM_REGION_ITCM, OS_GetInitArenaHi(MEM_REGION_ITCM));
    OS_SetArenaLo(MEM_REGION_ITCM, OS_GetInitArenaLo(MEM_REGION_ITCM));
    OS_SetArenaHi(MEM_REGION_DTCM, OS_GetInitArenaHi(MEM_REGION_DTCM));
    OS_SetArenaLo(MEM_REGION_DTCM, OS_GetInitArenaLo(MEM_REGION_DTCM));
    OS_SetArenaHi(MEM_REGION_SHARED, OS_GetInitArenaHi(MEM_REGION_SHARED));
    OS_SetArenaLo(MEM_REGION_SHARED, OS_GetInitArenaLo(MEM_REGION_SHARED));
    OS_SetArenaHi(MEM_REGION_WRAM, OS_GetInitArenaHi(MEM_REGION_WRAM));
    OS_SetArenaLo(MEM_REGION_WRAM, OS_GetInitArenaLo(MEM_REGION_WRAM));
}

// Sets up the extra main memory arena, and the memory protection regions when that arena is off.
void OS_InitArenaEx(void) {
    OS_SetArenaHi(MEM_REGION_MAIN_RAM_EXTRA, OS_GetInitArenaHi(MEM_REGION_MAIN_RAM_EXTRA));
    OS_SetArenaLo(MEM_REGION_MAIN_RAM_EXTRA, OS_GetInitArenaLo(MEM_REGION_MAIN_RAM_EXTRA));
    if (sArenaState.exArena) {
        if ((OS_GetConsoleType() & 3) != 1) {
            return;
        }
    }
    OS_SetProtectionRegion1(0x200002b);
    OS_SetProtectionRegion2(0x23e0021);
}

// Returns the Hi bound of the arena.
void *OS_GetArenaHi(OSArenaId id) {
    return ((void **) (OS_ARENA_INFO_BASE + 0x24))[id];
}

// Returns the Lo bound of the arena.
void *OS_GetArenaLo(OSArenaId id) {
    return ((void **) OS_ARENA_INFO_BASE)[id];
}

// Returns the Hi bound an arena starts out with.
void *OS_GetInitArenaHi(OSArenaId id) {
    switch (id) {
        case MEM_REGION_MAIN_RAM:
            return (void *) 0x23e0000;
        case MEM_REGION_MAIN_RAM_EXTRA:
            if (sArenaState.exArena == FALSE || (OS_GetConsoleType() & 3) == 1) {
                return NULL;
            }
            return (void *) 0x2700000;
        case MEM_REGION_ITCM:
            return (void *) 0x2000000;
        case MEM_REGION_DTCM: {
            u32 dtcmStart = HW_DTCM;
            u32 irqStackBottom = dtcmStart + 0x3f80 - (u32) SDK_IRQ_STACKSIZE;
            s32 sysSize = (s32) SDK_SYS_STACKSIZE;
            if (sysSize == 0) {
                return (void *) (dtcmStart < 0x27e0080 ? 0x27e0080 : dtcmStart);
            }
            if (sysSize < 0) {
                return (void *) (0x27e0080 - sysSize);
            }
            return (void *) (irqStackBottom - sysSize);
        }
        case MEM_REGION_SHARED:
            return (void *) 0x27ff680;
        case MEM_REGION_WRAM:
            return (void *) 0x37f8000;
        default:
            return NULL;
    }
}

// Returns the Lo bound an arena starts out with.
void *OS_GetInitArenaLo(OSArenaId id) {
    switch (id) {
        case MEM_REGION_MAIN_RAM:
            return (void *) 0x20ce200;
        case MEM_REGION_MAIN_RAM_EXTRA:
            if (sArenaState.exArena == FALSE || (OS_GetConsoleType() & 3) == 1) {
                return NULL;
            }
            return (void *) 0x23e0000;
        case MEM_REGION_ITCM:
            return (void *) 0x1ff83c0;
        case MEM_REGION_DTCM:
            return (void *) 0x27e0080;
        case MEM_REGION_SHARED:
            return (void *) 0x27ff000;
        case MEM_REGION_WRAM:
            return (void *) 0x37f8000;
        default:
            return NULL;
    }
}

// Stores the Hi bound of the arena.
void OS_SetArenaHi(OSArenaId id, void *newHi) {
    ((void **) (OS_ARENA_INFO_BASE + 0x24))[id] = newHi;
}

// Stores the Lo bound of the arena.
void OS_SetArenaLo(OSArenaId id, void *newLo) {
    ((void **) OS_ARENA_INFO_BASE)[id] = newLo;
}
