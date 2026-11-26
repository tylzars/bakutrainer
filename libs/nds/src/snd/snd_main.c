#include <nitro/snd.h>
#include <nitro/os.h>

static BOOL sndInitialized;
static OSMutex sndMutex;

void SND_Init(void) {
    if (sndInitialized != 0) {
        return;
    }
    sndInitialized = TRUE;
    OS_InitMutex(&sndMutex);
    SND_CommandInit();
    SND_AlarmInit();
}
