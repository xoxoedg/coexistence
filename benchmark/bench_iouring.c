#define _GNU_SOURCE
#include <stddef.h>
#include <stdint.h>

#include <errno.h>
#include <string.h>
#include <sys/mman.h>
#include <liburing.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>

static int uring_write(struct io_uring *ring, int fd, void *buff, uint64_t offset) {

    struct io_uring_sqe *sqe = io_uring_get_sqe(ring);
    struct io_uring_cqe *cqe;
    int ret = 0;
    if (sqe == NULL) {
        return -EBUSY;
    }
    io_uring_prep_write(sqe, fd, buff, 4096, offset);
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

static int uring_read(struct io_uring *ring, int fd, void *buff, uint64_t offset) {

    struct io_uring_sqe *sqe = io_uring_get_sqe(ring);
    struct io_uring_cqe *cqe;
    int ret = 0;
    if (sqe == NULL) {
        return -EBUSY;
    }
    io_uring_prep_read(sqe, fd, buff, 4096, offset);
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
    memset(mmap_buff, 0, size);
    *buff = mmap_buff;
    return 0;
}

static void free_buffer(size_t size, void *buff) {
    munmap(buff, size);
}


int main(void) {
    int fd = open("/dev/nvme0n1", O_RDWR | O_DIRECT);
    void *write_buff;
    void *read_buff;
    int return_code = 0;
    if (fd == -1) {
        perror("open");
        return -1;
    }

    if (create_buffer(4096, &write_buff) < 0) {
        close(fd);
        return -1;
    }

    if (create_buffer(4096, &read_buff) < 0) {
        free_buffer(4096, write_buff);
        close(fd);
        return -1;
    }

    struct io_uring ring;
    int ret = io_uring_queue_init(8, &ring, 0);

    if(ret < 0) {
        fprintf(stderr, "io_uring init failed\n");
        free_buffer(4096, write_buff);
        free_buffer(4096, read_buff);
        close(fd);
        return -1;
    }

    strcpy(write_buff, "WUFFWUFF");
    ret = uring_write(&ring, fd, write_buff, 0);
    if (ret < 0) {
        fprintf(stderr, "write failed %s\n", strerror(-ret));
        return_code = -1;
        goto cleanup;
    }

    ret = uring_read(&ring, fd, read_buff, 0);
    if (ret < 0) {
        fprintf(stderr, "read failed %s\n", strerror(-ret));
        return_code = -1;
        goto cleanup;
    }
    if (memcmp(write_buff, read_buff, 4096) == 0) {
    printf("Write/Read OK\n");
    } else {
    printf("Mismatch\n");
    }
    printf("%s\n", (char *)read_buff);



cleanup:
    io_uring_queue_exit(&ring);
    free_buffer(4096, write_buff);
    free_buffer(4096, read_buff);
    close(fd);
    return return_code;
}


