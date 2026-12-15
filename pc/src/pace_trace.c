// Test only, MGRPC_TRACE_PACE=1: logs the game's frame limiter every 5 seconds, to see where it runs below 60 fps
// (target [0x1f206ec] in thirds of a millisecond: 50 = 60 fps, 100 = 30 fps; [0x1f206d0] is the rate it came from).
#include "rt32.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static const uint32_t LIMITER_TARGET = 0x1f206ec;
static const uint32_t LIMITER_RATE = 0x1f206d0;
static const unsigned SAMPLE_SECONDS = 5;

static void *trace(void *unused) {
    (void)unused;
    for (unsigned second = 0;; second += SAMPLE_SECONDS) {
        sleep(SAMPLE_SECONDS);
        uint32_t target = *(volatile uint32_t *)G2H(LIMITER_TARGET);
        uint32_t rate = *(volatile uint32_t *)G2H(LIMITER_RATE);
        fprintf(stderr, "[pace] %us: target %u (%.1f fps) rate 0x%x\n", second, target, target ? 3000.0 / target : 0.0,
                rate);
    }
    return NULL;
}

void pace_trace_start(void) {
    if (!getenv("MGRPC_TRACE_PACE"))
        return;
    pthread_t thread;
    if (pthread_create(&thread, NULL, trace, NULL) == 0)
        pthread_detach(thread);
}
