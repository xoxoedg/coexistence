#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>

#define DURATION_SECONDS 5
#define DURATION_NS (DURATION_SECONDS * 1000000000ULL)
#define SSD_BYTES 500107862016
#define NUM_SLOTS (SSD_BYTES / 4096)
#define MAX_IOPS 2000000
#define MAX_SAMPLES (MAX_IOPS * DURATION_SECONDS)
#define WARMUP_SECONDS 5
#define WARMUP_NS (WARMUP_SECONDS * 1000000000ULL)

uint64_t calculate_percentiles(const uint64_t *sorted, uint64_t n, double p);
uint64_t next_random(void) ;
uint64_t now_ns(void); 
int compare(const void *a, const void *b);
uint64_t* create_latencies_buff(void);
int print_results(uint64_t *latencies, uint64_t ops, double seconds);
#endif
