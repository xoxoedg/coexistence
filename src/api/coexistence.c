#include "coexistence.h"
#include "../mem/memory.h"
#include "../nvme/nvme_io_commands.h"
#include "../nvme/nvme_log.h"
#include "../nvme/nvme_queue_manager.h"
#include "../nvme/nvme_types.h"
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

#define BAR0_SIZE 16384
#define PAGESIZE 4096
#define BLOCKSIZE 512

int coex_alloc_buffer(size_t size, struct dma_buffer *buffer) {
    int ret = create_dma_buffer(size, buffer);
    if (ret == -1) {
        fprintf(stderr, "Allocating Dma Buffer with size %zu failed\n", size);
        return -1;
    }
    return 0;
}

void coex_free_buffer(struct dma_buffer *buffer) {
    release_buffer(buffer->virtual_address);
}

int open_bar0(const char *ctrl) {
    char bar0[256];
    int n = snprintf(bar0, sizeof(bar0), "/sys/class/nvme/%s/device/resource0", ctrl);

    if (n < 0 || (size_t)n >= sizeof(bar0)) {
        fprintf(stderr, "open bar0: Path '%s' failed\n", ctrl);
        return -1;
    }

    int fd = open(bar0, O_RDWR);
    if (fd == -1) {
        perror("Failed to open bar0");
        return -1;
    }
    return fd;
}

void set_stride(struct coex_device *dev) {
    uint32_t cap = dev->bar0[1];
    uint32_t dstrd = cap & 0xF;
    uint32_t stride = 1 << (2 + dstrd);
    dev->stride = stride;
}

void set_version(struct coex_device *dev) {
    dev->vs = dev->bar0[2];
}
void set_fd_bar0(struct coex_device *dev, int fd) {
    dev->bar0_fd = fd;
}

int open_nvme_fd(char nvme_dev[]) {
    int nvme_fd = open(nvme_dev, O_RDONLY);

    if (nvme_fd == -1) {
        fprintf(stderr, "Failed to open dev: %s\n", nvme_dev);
        return -1;
    }
    return nvme_fd;
}

void set_nvme_fd(struct coex_device *dev, int fd) {
    dev->nvme_fd = fd;
}

int map_bar0(size_t size, int fd, struct coex_device *dev) {
    dev->bar0 = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);

    if (dev->bar0 == MAP_FAILED) {
        perror("mmap failed");
        return -1;
    }
    return 0;
}

int setup_queue_pair(struct coex_device *dev, uint16_t qid) {
    return create_queue_pair(&dev->queue_pair, dev->bar0, dev->stride, dev->nvme_fd, qid);
}

int coex_init(struct coex_device *dev, const char *ctrl, uint16_t qid) {
    dev->inflight = 0;
    int fd_bar0 = open_bar0(ctrl);
    if (fd_bar0 == -1) {
        return -1;
    }

    set_fd_bar0(dev, fd_bar0);

    int ret_map_bar0 = map_bar0(BAR0_SIZE, fd_bar0, dev);
    if (ret_map_bar0 == -1) {
        close(fd_bar0);
        return -1;
    }

    set_version(dev);
    set_stride(dev);
    // Todo aus parameter lesen
    int fd_nvme = open_nvme_fd("/dev/nvme0");
    if (fd_nvme == -1) {
        munmap((void *)dev->bar0, BAR0_SIZE);
        close(fd_bar0);
        return -1;
    }

    set_nvme_fd(dev, fd_nvme);
    int queue_pair_init_ret = setup_queue_pair(dev, qid);

    if (queue_pair_init_ret == -1) {
        munmap((void *)dev->bar0, BAR0_SIZE);
        close(fd_nvme);
        close(fd_bar0);
        fprintf(stderr, "Initializing Queue failed: %d", qid);
        return -1;
    }
    dev->cid = 0;

    return 0;
}

int execute_io(struct coex_device *dev, struct nvme_sq_entry *sq_entry,
    struct nvme_cq_entry *cq_entry, uint16_t current_cid) {
    submit_command(&dev->queue_pair.sq, *sq_entry);
    int poll_ret = poll_completion(&dev->queue_pair.cq, cq_entry);
    if (poll_ret == -1) {
        fprintf(stderr, "Polling time outed: Queue %d\n", dev->queue_pair.qid);
        return -1;
    }
    struct nvme_status_field status_field = parse_status_field(cq_entry->dw3 >> 17);
    uint32_t cid = get_cid(cq_entry->dw3);
    if (cid != current_cid) {
        fprintf(stderr, "Wrong cid (actual: %u | expected: %u)\n", cid, current_cid);
        return -1;
    }
    uint32_t sqid = get_sqid(cq_entry->dw2);
    if (sqid != dev->queue_pair.qid) {
        fprintf(stderr, "Wrong sqid (actual: %u | expected %u\n", sqid, dev->queue_pair.qid);
        return -1;
    }
    if (status_field.sct != 0 || status_field.sc != 0) {
        fprintf(
            stderr, "I/O failed with sct: %u / sc: 0x%02x\n", status_field.sct, status_field.sc);
        return -1;
    }

    log_cid(cq_entry->dw3);
    log_sqid(cq_entry->dw2);
    return 0;
}

int coex_read(struct coex_device *dev, uint64_t slba, uint16_t nlb, struct dma_buffer *buffer) {
    uint16_t current_cid = dev->cid;
    struct nvme_sq_entry sq_entry
        = create_read_entry(current_cid, slba, nlb, buffer->physical_address);
    struct nvme_cq_entry cq_entry;
    size_t bytes_to_read = (nlb + 1) * 512;

    if (bytes_to_read > buffer->size || bytes_to_read > PAGESIZE) {
        fprintf(stderr,
            "Programm tried to access more memory than reserved | reserved %zu accesed %zu\n",
            buffer->size, bytes_to_read);
        return -1;
    }
    dev->cid += 1;
    int execute_io_ret = execute_io(dev, &sq_entry, &cq_entry, current_cid);
    if (execute_io_ret == -1) {
        return -1;
    }
    return 0;
}

int coex_read_submit(
    struct coex_device *dev, uint64_t slba, uint16_t nlb, struct dma_buffer *buffer, uint16_t cid) {
    struct nvme_sq_entry sq_entry = create_read_entry(cid, slba, nlb, buffer->physical_address);
    size_t bytes_to_read = (nlb + 1) * 512;
    if (bytes_to_read > buffer->size || bytes_to_read > PAGESIZE) {
        fprintf(stderr,
            "Programm tried to access more memory than reserved | reserved %zu accesed %zu\n",
            buffer->size, bytes_to_read);
        return -1;
    }

    if (dev->inflight >= dev->queue_pair.sq.size - 1) {
        fprintf(stderr, "Queue is full\n");
        return -1;
    }

    submit_command(&dev->queue_pair.sq, sq_entry);
    dev->inflight += 1;

    return 0;
}

int coex_write_submit(
    struct coex_device *dev, uint64_t slba, uint16_t nlb, struct dma_buffer *buffer, uint16_t cid) {
    struct nvme_sq_entry sq_entry = create_write_entry(cid, slba, nlb, buffer->physical_address);
    size_t bytes_to_write = (nlb + 1) * 512;
    if (bytes_to_write > buffer->size || bytes_to_write > PAGESIZE) {
        fprintf(stderr,
            "Programm tried to access more memory than reserved | reserved %zu accesed %zu\n",
            buffer->size, bytes_to_write);
        return -1;
    }

    if (dev->inflight >= dev->queue_pair.sq.size - 1) {
        fprintf(stderr, "Queue is full\n");
        return -1;
    }
    submit_command(&dev->queue_pair.sq, sq_entry);
    dev->inflight += 1;

    return 0;
}

int coex_write(struct coex_device *dev, uint64_t slba, uint16_t nlb, struct dma_buffer *buffer) {
    uint16_t current_cid = dev->cid;
    struct nvme_sq_entry sq_entry
        = create_write_entry(current_cid, slba, nlb, buffer->physical_address);
    struct nvme_cq_entry cq_entry;
    size_t bytes_to_write = (nlb + 1) * 512;
    if (bytes_to_write > buffer->size || bytes_to_write > PAGESIZE) {
        fprintf(stderr,
            "Programm tried to access more memory than reserved | reserved %zu accesed %zu\n",
            buffer->size, bytes_to_write);
        return -1;
    }
    dev->cid += 1;
    int execute_io_ret = execute_io(dev, &sq_entry, &cq_entry, current_cid);
    if (execute_io_ret == -1) {
        return -1;
    }
    return 0;
};

int coex_poll(struct coex_device *dev, uint16_t *cid) {
    struct nvme_cq_entry cq_entry;
    if (dev->inflight == 0) {
        fprintf(stderr, "no outstanding commands in queue\n");
        return -1;
    }
    int poll_ret = poll_completion(&dev->queue_pair.cq, &cq_entry);
    if (poll_ret == -1) {
        fprintf(stderr, "Polling time outed: Queue %d\n", dev->queue_pair.qid);
        return -1;
    }
    dev->inflight -= 1;
    struct nvme_status_field status_field = parse_status_field(cq_entry.dw3 >> 17);
    uint16_t cq_cid = get_cid(cq_entry.dw3);
    *cid = cq_cid;
    uint16_t sqid = get_sqid(cq_entry.dw2);
    if (sqid != dev->queue_pair.qid) {
        fprintf(stderr, "Wrong sqid (actual: %u | expected %u)\n", sqid, dev->queue_pair.qid);
        return -1;
    }
    if (status_field.sct != 0 || status_field.sc != 0) {
        fprintf(
            stderr, "I/O failed with sct: %u / sc: 0x%02x\n", status_field.sct, status_field.sc);
        return -1;
    }

    log_cid(cq_entry.dw3);
    log_sqid(cq_entry.dw2);
    return 0;
}

int coex_close(struct coex_device *dev) {
    int ret = delete_queue_pair(dev->nvme_fd, &dev->queue_pair);
    munmap((void *)dev->bar0, BAR0_SIZE);
    close(dev->bar0_fd);
    close(dev->nvme_fd);
    return ret;
}
