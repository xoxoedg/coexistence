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

struct slot {
    struct dma_buffer buffer;
    uint64_t before;
};

static void free_slot_array(int index, struct slot slots[]) {
    for (int i = 0; i < index; i++) {
        coex_free_buffer(&slots[i].buffer);
    }
}

static int create_slot_array(uint16_t qd, struct slot slots[]) {
    for (int i = 0; i < qd; i++) {
        struct slot b_slot = { 0 };
        struct dma_buffer buff;
        if (coex_alloc_buffer(4096, &buff) == -1) {
            fprintf(stderr, "Failed to create slot entries\n");
            free_slot_array(i, slots);
            return -1;
        }
        memset(buff.virtual_address, 1, 4096);
        b_slot.buffer = buff;
        slots[i] = b_slot;
    }
    return 0;
}

static int coex_io(struct coex_device *dev, uint64_t slba, struct dma_buffer *buff, int is_write) {
    if (is_write) {
        return coex_write(dev, slba, 7, buff);
    } else {
        return coex_read(dev, slba, 7, buff);
    }
}

static int coex_async_io(
    struct coex_device *dev, uint64_t slba, struct dma_buffer *buff, int is_write, uint16_t cid) {
    if (is_write) {
        return coex_write_submit(dev, slba, 7, buff, cid);
    } else {
        return coex_read_submit(dev, slba, 7, buff, cid);
    }
}

static uint64_t get_next_slba(uint64_t *seq_lba, struct bench_config config) {
    if (config.isRandom) {
        return (next_random() % NUM_SLOTS) * 8;
    }
    uint64_t slba = *seq_lba;
    *seq_lba = (*seq_lba + 8) % (NUM_SLOTS * 8);

    return slba;
}

int main(int argc, char *argv[]) {
    struct bench_stats stats;
    struct slot slots[MAX_QD];
    struct bench_config config;
    int return_code = 0;
    struct coex_device dev;
    int ret = argument_parser(argc, argv, &config);
    if (ret == -1) {
        return -1;
    }

    uint64_t ops = 0;
    if (coex_init(&dev, "nvme0", 5) == -1) {
        fprintf(stderr, "Init failed\n");
        return -1;
    }

    if (create_slot_array(config.qd, slots) == -1) {
        coex_close(&dev);
        return -1;
    };
    uint64_t *latencies = create_samples_buff();
    if (latencies == NULL) {
        fprintf(stderr, "Failed to allocate laenty array\n");
        free_slot_array(config.qd, slots);
        coex_close(&dev);
        return -1;
    }
    uint64_t *timestamps = create_samples_buff();
    if (timestamps == NULL) {
          fprintf(stderr, "Failed to allocate timestamps array\n");
        free_slot_array(config.qd, slots);
        free(latencies);
        coex_close(&dev);
        return -1;
    }
    uint64_t seq_lba = 0;
    uint64_t start_warm_up = now_ns();
    while (now_ns() - start_warm_up < WARMUP_NS) {
        uint64_t slba = get_next_slba(&seq_lba, config);
        if (coex_io(&dev, slba, &slots[0].buffer, config.isWrite) == -1) {
            fprintf(stderr, "Coex warump failed SLBA: %" PRIu64 "\n", slba);
            return_code = -1;
            goto cleanup;
        }
    }

    for (uint16_t i = 0; i < config.qd; i++) {
        uint64_t slba = get_next_slba(&seq_lba, config);
        uint64_t before = now_ns();
        slots[i].before = before;
        // Warumps immer read (turbowritebuffer)
        if (coex_async_io(&dev, slba, &slots[i].buffer, 0, i) == -1) {
            fprintf(stderr, "Coex %s async failed SLBA %" PRIu64 "\n", argv[1], slba);
            return_code = -1;
            goto cleanup;
        };
    }

    uint64_t start = now_ns();
    while (now_ns() - start < DURATION_NS && ops < MAX_SAMPLES) {
        uint16_t cid;
        uint64_t slba = get_next_slba(&seq_lba, config);
        if (coex_poll(&dev, &cid) == -1) {
            fprintf(stderr, "Coex %s failed SLBA: %" PRIu64 "\n", argv[1], slba);
            return_code = -1;
            goto cleanup;
        }
        uint64_t after = now_ns();
        latencies[ops] = after - slots[cid].before;
        ops++;
        timestamps[ops] = after - start; 
        uint64_t before = now_ns();
        slots[cid].before = before;
        if (coex_async_io(&dev, slba, &slots[cid].buffer, config.isWrite, cid) == -1) {
            fprintf(stderr, "Coex %s async failed SLBA %" PRIu64 "\n", argv[1], slba);
            return_code = -1;
            goto cleanup;
        }
    }

    uint64_t elapsed = now_ns() - start;
    double seconds = (double)elapsed / 1000000000.0;
    if (ops == MAX_SAMPLES) {
        fprintf(stderr, "Max samples size reached|Time: %.2f\n", seconds);
    }

    while (dev.inflight > 0) {
        uint16_t cid;
        if (coex_poll(&dev, &cid) == -1) {
            return_code = -1;
            goto cleanup;
        }
    }

    if (write_csv_samples(config.csv, timestamps, latencies, ops)) {
        return_code = -1;
        goto cleanup;
    }

    if (fill_bench_stats(&stats, latencies, ops, elapsed) == -1) {
        fprintf(stderr, "Failed to generate stats\n");
        return_code = -1;
        goto cleanup;
    };

    if (write_csv_summary(&stats, "coex", &config) == -1) {
        return_code = -1;
        goto cleanup;
    };
    print_results(latencies, ops, seconds);

cleanup:
    free(latencies);
    free_slot_array(config.qd, slots);
    coex_close(&dev);
    free(timestamps);
    return return_code;
}
