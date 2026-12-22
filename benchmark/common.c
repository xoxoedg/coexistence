#include <inttypes.h>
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

uint64_t *create_samples_buff(void) {
    uint64_t *samples = malloc(MAX_SAMPLES * sizeof(uint64_t));

    if (samples == NULL) {
        return NULL;
    }
    memset(samples, 0, MAX_SAMPLES * sizeof(uint64_t));
    return samples;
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

int fill_bench_stats(struct bench_stats *stats, uint64_t *latencies, uint64_t ops, uint64_t duration_ns) {
    if(ops == 0) {
        fprintf(stderr, "No operations \n");
        return -1;
    }
    
     uint64_t sum = 0;
     for (uint64_t i=0; i < ops; i++) {
        sum += latencies[i];
    }
    double duration_seconds =  duration_ns / 1000000000.0;
    qsort(latencies, ops, sizeof(uint64_t), compare);
    stats->duration_ns = duration_ns;
    stats->ops = ops;
    stats->average = ((double) sum / ops);
    stats->iops = (double) ops / duration_seconds;
    stats->max_lat = latencies[ops-1];
    stats->min_lat = latencies[0];
    stats->percentile_50_00 = calculate_percentiles(latencies, ops, 50.0);
    stats->percentile_95_00 = calculate_percentiles(latencies, ops, 95.0);
    stats->percentile_99_00 = calculate_percentiles(latencies, ops, 99.0);
    stats->percentile_99_90 = calculate_percentiles(latencies, ops, 99.90);
    stats->percentile_99_99 = calculate_percentiles(latencies, ops, 99.99);
    stats->percentile_99_999 = calculate_percentiles(latencies, ops, 99.999);

    return 0;
}

int argument_parser(int argc, char *argv[], struct bench_config *config){
    char *end;
    if (argc != 5) {
        fprintf(stderr, "Program failed: ./bench <op> <qd> <csv> <mode>\n");
        return -1;
    }

    unsigned long qd = strtoul(argv[2], &end, 10);
    if (qd < MIN_QD || qd > MAX_QD) {
        fprintf(stderr, "QD min: 1 | QD max: 256");
        return -1;
    }

    if (strcmp(argv[4], "random") == 0) {
        config->isRandom = 1;
        config->mode = "random";
    } else if(strcmp(argv[4], "sequential") == 0){
        config->isRandom = 0;
        config->mode = "sequential";
    } else {
        fprintf(stderr, "not valid mode: %s\n", argv[4]);
        return -1;
    }

    if (strcmp(argv[1], "write") == 0) {
        config->isWrite = 1;
    } else if (strcmp(argv[1], "read") == 0) {
        config->isWrite = 0;
    } else {
        fprintf(stderr, "Non valid operation: %s\n", argv[1]);
        return -1;
    }

    config->csv = argv[3];
    config->qd = (uint16_t) (qd);

    return 0;
}

int write_csv_samples(const char *path, const uint64_t *timestamps,const uint64_t *latencies, uint64_t ops) {
    FILE *file = fopen(path, "w");
    if (file == NULL) {
        perror("fopen failed");
        return -1;
    }
    fprintf(file, "t_ns,lat_ns\n");
    for (uint64_t i = 0; i< ops;i++) {
        fprintf(file, "%" PRIu64 ",%" PRIu64 "\n", timestamps[i],latencies[i]);
    }

    if (fclose(file) != 0) {
        perror("fclose failed");
        return -1;
    }
    return 0;
}


int write_csv_summary(const struct bench_stats *stats, const char* name, const struct bench_config *config) {
    FILE *file;
    file = fopen("../ts_summary.csv", "a");

    if (file == NULL) {
        perror("fopen failed");
        return -1;
    }
    if (ftell(file) == 0) {
        fprintf(file, "name,mode,op,qd,ops,durations_ns,iops,avg_ns,min_ns,max_ns,p50_ns,p95_ns,p99_ns,p99_9_ns,p99_99_ns,p99_999_ns\n");
    }

    fprintf(file,"%s,%s,%s,%u,%" PRIu64 ",%" PRIu64 ",%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f\n",
            name,
            config->mode,
            config->isWrite ? "write" : "read" ,
            config->qd,
            stats->ops,
            stats->duration_ns,
            stats->iops,
            stats->average,
            stats->min_lat,
            stats->max_lat,
            stats->percentile_50_00,
            stats->percentile_95_00,
            stats->percentile_99_00,
            stats->percentile_99_90,
            stats->percentile_99_99,
            stats->percentile_99_999
            );

     if (fclose(file) != 0) {
        perror("fclose failed");
        return -1;
    }
    return 0;
}

