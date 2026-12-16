#include "../src/api/coexistence.h"
#include "../src/nvme/nvme_types.h"
#include "common.h"
#include <float.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int coex_io(struct coex_device *dev, uint64_t slba, struct dma_buffer *buff, int is_write) {
    if (is_write) {
        return coex_write(dev, slba, 7, buff);
    } else {
        return coex_read(dev, slba, 7, buff);
    }
}


int main(int argc, char *argv[]) {
    int is_write;
    if (argc < 2) {
        fprintf(stderr, "Add cmd parameter: read|write\n");
        return -1;
    }
    if (strcmp(argv[1], "write") == 0) {
        is_write = 1;
    } else if (strcmp(argv[1], "read") == 0) {
        is_write = 0;
    } else {
        fprintf(stderr, "Non valid operation: %s\n", argv[1]);
        return -1;
    }

    struct coex_device dev;
    struct dma_buffer buff;
    uint64_t ops = 0;
    if (coex_init(&dev, "nvme0", 5) == -1) {
        fprintf(stderr, "Init failed\n");
        return -1;
    }

    if (coex_alloc_buffer(4096, &buff) == -1) {
        coex_close(&dev);
        return -1;
    }

    memset(buff.virtual_address, 1, 4096);

    uint64_t *latencies = create_latencies_buff();
    if (latencies == NULL) {
        fprintf(stderr, "Failed to allocate laenty array\n");
        coex_free_buffer(&buff);
        coex_close(&dev);
        return -1;
    }
    uint64_t start_warm_up = now_ns();
    while (now_ns() - start_warm_up < WARMUP_NS) {
        uint64_t slba = (next_random() % NUM_SLOTS) * 8;
        if (coex_io(&dev, slba, &buff, is_write) == -1) {
            fprintf(stderr, "Coex %s failed SLBA: %" PRIu64 "\n", argv[1] ,slba);
            free(latencies);
            coex_free_buffer(&buff);
            coex_close(&dev);
            return -1;
        }
    }

    uint64_t start = now_ns();
    while (now_ns() - start < DURATION_NS && ops < MAX_SAMPLES) {

        uint64_t slba = (next_random() % NUM_SLOTS) * 8;
        uint64_t before = now_ns();
        if (coex_io(&dev, slba, &buff, is_write) == -1) {
            fprintf(stderr, "Coex %s failed SLBA: %" PRIu64 "\n", argv[1],slba);
            free(latencies);
            coex_free_buffer(&buff);
            coex_close(&dev);
            return -1;
        }
        uint64_t after = now_ns();
        latencies[ops] = after - before;
        ops++;
    }

    uint64_t elapsed = now_ns() - start;
    double seconds = (double)elapsed / 1000000000.0;
    if (ops == MAX_SAMPLES) {
        fprintf(stderr, "Max samples size reached|Time: %.2f\n", seconds);
    }

    print_results(latencies, ops, seconds);

    coex_free_buffer(&buff);
    coex_close(&dev);
    free(latencies);
    return 0;
}
