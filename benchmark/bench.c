#include "../src/api/coexistence.h"
#include "../src/nvme/nvme_types.h"
#include <float.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#define DURATION_SECONDS 5
#define DURATION_NS (DURATION_SECONDS * 1000000000ULL)
#define SSD_BYTES 500107862016
#define NUM_SLOTS (SSD_BYTES / 4096)
static uint64_t rng_state = 42;

uint64_t next_random(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

int main() {
    struct coex_device dev;
    struct dma_buffer buff;
    if (coex_init(&dev, "nvme0", 5) == -1) {
        fprintf(stderr, "Init failed\n");
        return -1;
    }

    if (coex_alloc_buffer(4096, &buff) == -1) {
        coex_close(&dev);
        return -1;
    }

    double max = 0;
    double min = DBL_MAX;
    double sum = 0;
    uint64_t ops = 0;
    uint64_t start = now_ns();
    while (now_ns() - start < DURATION_NS) {

        uint64_t slba = (next_random() % NUM_SLOTS) * 8;
        uint64_t before = now_ns();
        if (coex_read(&dev, slba, 7, &buff) == -1) {
            coex_free_buffer(&buff);
            coex_close(&dev);
            return -1;
        }
        ops++;
        uint64_t after = now_ns();
        double latency = (after - before) / 1000.0;
        sum += latency;

        if (latency > max) {
            max = latency;
        }
        if (latency < min) {
            min = latency;
        }

    }
    uint64_t elapsed = now_ns() - start;
    double seconds = elapsed / 1000000000.0;
    double iops = ops / seconds;

    printf("IOPS: %.2f iops\n", iops);
    printf("Max Latency: %.2f us\n", max);
    printf("Min Latency: %.2f us\n", min);
    printf("Average: %.2f us \n", sum / (double) ops);

    coex_free_buffer(&buff);
    coex_close(&dev);
    return 0;
}
