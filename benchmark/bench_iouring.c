#define _GNU_SOURCE

#include <asm-generic/errno-base.h>
#include <inttypes.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include "common.h"
#include <string.h>
#include <sys/mman.h>
#include <liburing.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>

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

static int create_buffer(size_t size, void** buff) {
     void* mmap_buff = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (mmap_buff == MAP_FAILED) {
        perror("mmap  buffer");
        return -1;
    }
    memset(mmap_buff, 1, size);
    *buff = mmap_buff;
    return 0;
}

static void free_buffer(size_t size, void *buff) {
    munmap(buff, size);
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

    uint64_t ops = 0;
    int fd = open("/dev/nvme0n1", O_RDWR | O_DIRECT);
    void *buffer;
    int return_code = 0;
    if (fd == -1) {
        perror("open");
        return -1;
    }


    if (create_buffer(4096, &buffer) < 0) {
        close(fd);
        return -1;
    }

    struct io_uring ring;
    int ret = io_uring_queue_init(8, &ring, 0);

    if(ret < 0) {
        fprintf(stderr, "io_uring init failed\n");
        free_buffer(4096, buffer);
        close(fd);
        return -1;
    }


    uint64_t* latencies = create_latencies_buff();
    if (latencies == NULL) {
        fprintf(stderr, "Failed to allocate laenty array\n");
        return_code = -1;
        goto cleanup;
    }

    uint64_t start_warm_up = now_ns();
    while (now_ns() - start_warm_up < WARMUP_NS) {
        uint64_t slot = (next_random() % NUM_SLOTS);
        uint64_t offset = slot * 4096;
       if (uring_io(&ring, fd, buffer, offset, is_write) < 0) {
            fprintf(stderr, "Io_uring warm up %s failed offset: %" PRIu64"\n", argv[1], offset);
            free(latencies);
            return_code = -1;
            goto cleanup;
        }
    }

    uint64_t start = now_ns();
    while (now_ns() - start < DURATION_NS && ops < MAX_SAMPLES) {

        uint64_t slot = (next_random() % NUM_SLOTS);
        uint64_t offset = slot * 4096;
        uint64_t before = now_ns();
        if (uring_io(&ring, fd, buffer, offset, is_write) < 0) {
            fprintf(stderr, "Io_uring %s failed offset: %" PRIu64"\n", argv[1] ,offset);
            free(latencies);
            return_code = -1;
            goto cleanup;
        }
        uint64_t after = now_ns();
        latencies[ops] = after - before;
        ops++;
    }
     uint64_t elapsed = now_ns() - start;
    double seconds = elapsed / 1000000000.0;
    if (ops == MAX_SAMPLES) {
        fprintf(stderr, "Max samples size reached|Time: %.2f\n", seconds);
    }

    print_results(latencies, ops, seconds);


    free(latencies); 



cleanup:
    io_uring_queue_exit(&ring);
    free_buffer(4096, buffer);
    close(fd);
    return return_code;
}


