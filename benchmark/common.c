#include "common.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint64_t rng_state = 42;



uint64_t calculate_percentiles(const uint64_t *sorted, uint64_t n, double p) {
    double position = ceil(p / 100.0 * n);
    uint64_t index = (uint64_t)position - 1;
    return sorted[index];
}

int compare(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    if (x < y) {
        return -1;
    } else if (x > y) {
        return 1;
    } else {
        return 0;
    }
}

uint64_t next_random(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}

uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

uint64_t *create_latencies_buff(void) {
    uint64_t *latencies = malloc(MAX_SAMPLES * sizeof(uint64_t));

    if (latencies == NULL) {
        return NULL;
    }
    memset(latencies, 0, MAX_SAMPLES * sizeof(uint64_t));
    return latencies;
}

int print_results(uint64_t *latencies, uint64_t ops, double seconds) {
    if (ops == 0) {
        fprintf(stderr, "No operations \n");
        return -1;
    }
    uint64_t sum = 0;
    double iops = (double) ops / seconds;
    qsort(latencies, ops, sizeof(uint64_t), compare);

    for (uint64_t i=0; i < ops; i++) {
        sum += latencies[i];
    }

    printf("IOPS: %.2f iops\n", iops);
    printf("Average: %.2f us\n", ((double) sum /  ops)/ 1000.0);
    printf("Max Latency: %.2f us\n", latencies[ops - 1] / 1000.0);
    printf("Min Latency: %.2f us\n", latencies[0] / 1000.0);
    printf("99 Perzentile: %.2f us\n", calculate_percentiles(latencies, ops, 99.0) / 1000.0);
    printf("95 Perzentile: %.2f us\n", calculate_percentiles(latencies, ops, 95.0) / 1000.0);
    printf("50 Perzentile: %.2f us\n", calculate_percentiles(latencies, ops, 50.0) / 1000.0);
    printf("99.9 Perzentile: %.2f us\n", calculate_percentiles(latencies, ops, 99.9) / 1000.0);

    return 0; 
}


