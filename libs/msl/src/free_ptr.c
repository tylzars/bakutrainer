#include <stdlib.h>
#include <runtime.h>

void FreeIfNotNull(void *ptr) {
    if (ptr != 0) {
        free(ptr);
    }
}
