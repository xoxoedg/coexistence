#include "../src/api/coexistence.h"
#include "/home/returnes/Development/coexistence/src/nvme/nvme_types.h"
#include <bits/time.h>
#include <stdio.h>
#include <stdint.h>
#include <time.h>

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000000ULL + (uint64_t) ts.tv_nsec;
}

int main() {
    struct coex_device dev;
    struct dma_buffer buff;
    if(coex_init(&dev, "nvme0", 5) == -1) {
        fprintf(stderr, "Init failed\n");
        return -1;
    }
    if(coex_alloc_buffer(4096, &buff)== -1) {
        coex_close(&dev);
        return -1;
    }

    uint64_t before = now_ns();
    if(coex_read(&dev, 1, 7, &buff) == -1) {
        coex_free_buffer(&buff);
        coex_close(&dev);
        return -1;
    }
    uint64_t after = now_ns();
    double latency = (after - before) / 1000.0;
    printf("data: %.21s\n", (char *)buff.virtual_address);
    printf("latency: %.2f \n", latency);


    coex_free_buffer(&buff);
    coex_close(&dev);
    return 0;
}
