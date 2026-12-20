#define _GNU_SOURCE
#include <sys/types.h>

#include "common.h"
#include <asm-generic/errno-base.h>
#include <fcntl.h>
#include <inttypes.h>
#include <liburing.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

struct slot {
    void *buffer;
    uint64_t before;
};

static void free_buffer(size_t size, void *buff) {
    munmap(buff, size);
}

static int create_buffer(size_t size, void **buff) {
    void *mmap_buff = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (mmap_buff == MAP_FAILED) {
        perror("mmap  buffer");
        return -1;
    }
    memset(mmap_buff, 1, size);
    *buff = mmap_buff;
    return 0;
}

static void free_slot_array(int index, struct slot slots[]) {
    for (int i = 0; i < index; i++) {
        free_buffer(4096, slots[i].buffer);
    }
}

static int create_slot_array(uint16_t qd, struct slot slots[]) {
    for (int i = 0; i < qd; i++) {
        struct slot b_slot = { 0 };
        void *buffer;
        if (create_buffer(4096, &buffer) == -1) {
            fprintf(stderr, "Failed to create slot entries\n");
            free_slot_array(i, slots);
            return -1;
        }
        b_slot.buffer = buffer;
        slots[i] = b_slot;
    }
    return 0;
}
static int uring_io(struct io_uring *ring, int fd, void *buff, uint64_t offset, int is_write) {

    struct io_uring_sqe *sqe = io_uring_get_sqe(ring);
    struct io_uring_cqe *cqe;
    int ret = 0;
    if (sqe == NULL) {
        return -EBUSY;
    }

    if (is_write) {
        io_uring_prep_write(sqe, fd, buff, 4096, offset);
    } else {
        io_uring_prep_read(sqe, fd, buff, 4096, offset);
    }

    ret = io_uring_submit(ring);
    if (ret < 0) {
        return ret;
    }

    ret = io_uring_wait_cqe(ring, &cqe);
    if (ret < 0) {
        return ret;
    }

    int res = cqe->res;
    io_uring_cqe_seen(ring, cqe);
    if (res < 0) {
        return res;
    }

    if (res != 4096) {
        return -EIO;
    }

    return 0;
}

static int uring_async_io(struct io_uring *ring, int fd, void *buff, uint64_t offset, int is_write, uint16_t cid) {
    struct io_uring_sqe *sqe = io_uring_get_sqe(ring);
  
    int ret = 0;
    if (sqe == NULL) {
        return -EBUSY;
    }

    if (is_write) {
        io_uring_prep_write(sqe, fd, buff, 4096, offset);
    } else {
        io_uring_prep_read(sqe, fd, buff, 4096, offset);
    }

    io_uring_sqe_set_data64(sqe, cid);

    ret = io_uring_submit(ring);
    if (ret < 0) {
        return ret;
    }
    return 0;
}

static int io_uring_get(struct io_uring *ring, uint16_t *cid) {
    int ret = 0;
    struct io_uring_cqe *cqe;
    ret = io_uring_wait_cqe(ring, &cqe);
    if (ret < 0) {
        return ret;
    }

    *cid = (uint16_t)cqe->user_data;
    int res = cqe->res;
    io_uring_cqe_seen(ring, cqe);
    if (res < 0) {
        return res;
    }

    if (res != 4096) {
        return -EIO;
    }
    return 0;

}

static uint64_t get_next_block_offset(uint64_t *seq_block, struct bench_config config) {
    if (config.isRandom) {
        return (next_random() % NUM_SLOTS) * 4096;
    }
    uint64_t block = *seq_block;
    *seq_block = (*seq_block + 1) % NUM_SLOTS; 

    return block * 4096;
}

int main(int argc, char *argv[]) {
    struct bench_stats stats;
    struct slot slots[MAX_QD];
    struct bench_config config;
    int ret = argument_parser(argc, argv, &config);

    if (ret == -1) {
        return -1;
    }

    uint64_t ops = 0;
    int fd = open("/dev/nvme0n1", O_RDWR | O_DIRECT);
    int return_code = 0;
    if (fd == -1) {
        perror("open");
        return -1;
    }

    struct io_uring ring;
    ret = io_uring_queue_init(config.qd, &ring, 0);

    if (ret < 0) {
        fprintf(stderr, "io_uring init failed\n");
        close(fd);
        return -1;
    }

    if (create_slot_array(config.qd, slots) == -1) {
        return_code = -1;
        goto cleanup_without_slot_array;
    };

    uint64_t *latencies = create_samples_buff();
    if (latencies == NULL) {
        fprintf(stderr, "Failed to allocate laenty array\n");
        return_code = -1;
        goto cleanup_without_latencies;
    }
    uint64_t *timestamps = create_samples_buff();
    if(timestamps == NULL) {
        fprintf(stderr, "Failed to allocate samples array\n");
        return_code = -1;
        goto cleanup_without_timestamps;
    }

    uint64_t seq_block = 0;
    uint64_t start_warm_up = now_ns();
    while (now_ns() - start_warm_up < WARMUP_NS) {
        uint64_t block_offset = get_next_block_offset(&seq_block, config);
        if (uring_io(&ring, fd, slots[0].buffer, block_offset, config.isWrite) < 0) {
            fprintf(stderr, "Io_uring warm up %s failed offset: %" PRIu64 "\n", argv[1], block_offset);
            return_code = -1;
            goto cleanup;
        }
    }

    for (uint16_t i = 0; i < config.qd; i++) {
        uint64_t block_offset = get_next_block_offset(&seq_block, config);
        uint64_t before = now_ns();
        slots[i].before = before;
        if (uring_async_io(&ring, fd, slots[i].buffer, block_offset, config.isWrite, i) < 0) {
            fprintf(stderr, "Io_uring %s failed offset: %" PRIu64 "\n", argv[1], block_offset);
            return_code = -1;
            goto cleanup;
        };
    }

    uint64_t start = now_ns();
    while (now_ns() - start < DURATION_NS && ops < MAX_SAMPLES) {
        uint16_t cid;
        uint64_t block_offset = get_next_block_offset(&seq_block, config);
        if (io_uring_get(&ring, &cid) < 0) {
            fprintf(stderr, "Io_uring get %s failed offset: %" PRIu64 "\n", argv[1], block_offset);
            return_code = -1;
            goto cleanup;
        }
        uint64_t after = now_ns();
        latencies[ops] = after - slots[cid].before;
        timestamps[ops] = after - start;
        ops++;

        slots[cid].before = now_ns();
        if (uring_async_io(&ring, fd, slots[cid].buffer, block_offset, config.isWrite, cid) < 0) {
            fprintf(stderr, "Io_uring %s failed offset: %" PRIu64 "\n", argv[1], block_offset);
            return_code = -1;
            goto cleanup;
        }
           }
    uint64_t elapsed = now_ns() - start;
    double seconds = elapsed / 1000000000.0;
    if (ops == MAX_SAMPLES) {
        fprintf(stderr, "Max samples size reached|Time: %.2f\n", seconds);
    }


    for (int i=0; i<config.qd;i++) {
        uint16_t cid;
        if(io_uring_get(&ring, &cid) < 0) {
            return_code = -1;
            goto cleanup;
        }
    }
    if(write_csv_samples(config.csv, timestamps,latencies, ops)) {
        return_code = -1;
        goto cleanup;
    }

    if(fill_bench_stats(&stats, latencies, ops, elapsed) == -1) {
        fprintf(stderr, "Failed to generate stats\n");
        return_code = -1;
        goto cleanup;
    };

    if(write_csv_summary(&stats, "io_uring", &config) == -1) {
        return_code = -1;
        goto cleanup;
    };
    print_results(latencies, ops, seconds);

cleanup:
    io_uring_queue_exit(&ring);
    free_slot_array(config.qd, slots);
    close(fd);
    free(latencies);
    free(timestamps);
    return return_code;


cleanup_without_slot_array:
    io_uring_queue_exit(&ring);
    close(fd);
    return return_code;

cleanup_without_latencies:
    free_slot_array(config.qd, slots);
    io_uring_queue_exit(&ring);
    close(fd);
    return return_code;


cleanup_without_timestamps:
    free_slot_array(config.qd, slots);
    free(latencies);
    io_uring_queue_exit(&ring);
    close(fd);
    return return_code;
}
