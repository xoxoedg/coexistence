#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>

#define DURATION_SECONDS 90
#define DURATION_NS (DURATION_SECONDS * 1000000000ULL)
#define SSD_BYTES 500107862016
#define NUM_SLOTS (SSD_BYTES / 4096)
#define MAX_IOPS 600000
#define MAX_SAMPLES (MAX_IOPS * DURATION_SECONDS)
#define WARMUP_SECONDS 5
#define WARMUP_NS (WARMUP_SECONDS * 1000000000ULL)
#define MAX_QD 256 
#define MIN_QD 1

struct bench_config {
    uint16_t qd;
    char *csv;
    int isWrite;
    int isRandom;
    char *mode;
};

struct bench_stats {
    uint64_t ops;
    uint64_t duration_ns;
    double iops;
    double percentile_95_00;
    double percentile_99_00;
    double percentile_99_90;
    double percentile_99_99;
    double percentile_99_999;
    double percentile_50_00;
    double average;
    double min_lat;
    double max_lat;
};
int fill_bench_stats(
    struct bench_stats *stats, uint64_t *latencies, uint64_t ops, uint64_t duration_ns);
int write_csv_summary(
    const struct bench_stats *stats, const char *name, const struct bench_config *config);
int write_csv_samples(const char *path, const uint64_t *timestamps,const uint64_t *latencies, uint64_t ops);
int argument_parser(int argc, char *argv[], struct bench_config *config);
uint64_t calculate_percentiles(const uint64_t *sorted, uint64_t n, double p);
uint64_t next_random(void);
uint64_t now_ns(void);
int compare(const void *a, const void *b);
uint64_t *create_samples_buff(void);
int print_results(uint64_t *latencies, uint64_t ops, double seconds);
#endif
