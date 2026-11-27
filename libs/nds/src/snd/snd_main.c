#include <nitro/snd.h>
#include <nitro/os.h>

static BOOL sSndInitialized;
static OSMutex sSndMutex;

// Sets up the sound library once: the mutex, the command queue and the alarm table.
void SND_Init(void) {
    if (sSndInitialized != 0) {
        return;
    }
    sSndInitialized = 1;
    OS_InitMutex(&sSndMutex);
    SND_CommandInit();
    SND_AlarmInit();
}
