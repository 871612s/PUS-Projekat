// LINUX
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/wait.h>

#include <poll.h>
#include <errno.h>

#include <signal.h>
#include <time.h>
#include <stdint.h>

// MYCHARDEV
#include "mychardev_ioctl.h"

#define DEVICE_PATH             "/dev/mydevice"
#define BUFFER_SIZE             256U
#define TEST_LIMIT              8U
#define BLOCK_TIMEOUT_SECONDS   5
#define POLL_TIMEOUT_MS         4000
#define UNKNOWN_IOCTL           _IO('X', 0x7f)

static volatile sig_atomic_t signal_received = 0;

static void signal_handler(int signo)
{
    (void)signo;
    signal_received = 1;
}

static void fail(const char *message)
{
    fprintf(stderr, "[FAIL] %s\n", message);
    exit(EXIT_FAILURE);
}

static int open_device(int flags)
{
    int fd = open(DEVICE_PATH, flags);

    if (fd < 0)
    {
        perror("open " DEVICE_PATH);
        exit(EXIT_FAILURE);
    }

    return fd;
}

static void clear_device(int fd)
{
    if (ioctl(fd, MYDEVICE_CLEAR) < 0)
    {
        perror("MYDEVICE_CLEAR");
        exit(EXIT_FAILURE);
    }
}

static void set_limit(int fd, __u32 limit)
{
    if (ioctl(fd, MYDEVICE_SET_LIMIT, &limit) < 0)
    {
        perror("MYDEVICE_SET_LIMIT");
        exit(EXIT_FAILURE);
    }
}

static __u32 get_size(int fd)
{
    __u32 value = 0;

    if (ioctl(fd, MYDEVICE_GET_SIZE, &value) < 0)
    {
        perror("MYDEVICE_GET_SIZE");
        exit(EXIT_FAILURE);
    }

    return value;
}

static __u32 get_limit(int fd)
{
    __u32 value = 0;

    if (ioctl(fd, MYDEVICE_GET_LIMIT, &value) < 0)
    {
        perror("MYDEVICE_GET_LIMIT");
        exit(EXIT_FAILURE);
    }

    return value;
}

static void expect_u32(const char *description,
                       __u32 actual,
                       __u32 expected)
{
    if (actual != expected)
    {
        fprintf(stderr,
                "[FAIL] %s: expected %u, got %u.\n",
                description,
                expected,
                actual);
        exit(EXIT_FAILURE);
    }

    printf("[PASS] %s = %u\n", description, actual);
}

static void expect_errno_ioctl(int fd,
                               unsigned long request,
                               void *argument,
                               int expected_errno,
                               const char *description)
{
    int result;
    int saved_errno;

    errno = 0;
    result = ioctl(fd, request, argument);
    saved_errno = errno;

    if (result != -1 || saved_errno != expected_errno)
    {
        fprintf(stderr,
                "[FAIL] %s: expected -1/%s, got result=%d, errno=%d (%s).\n",
                description,
                strerror(expected_errno),
                result,
                saved_errno,
                saved_errno ? strerror(saved_errno) : "no error");
        exit(EXIT_FAILURE);
    }

    printf("[PASS] %s returned %s.\n",
           description,
           strerror(expected_errno));
}

static void expect_set_limit_errno(int fd,
                                   __u32 requested_limit,
                                   int expected_errno,
                                   const char *description)
{
    expect_errno_ioctl(fd,
                       MYDEVICE_SET_LIMIT,
                       &requested_limit,
                       expected_errno,
                       description);
}

static void seek_to(int fd, off_t position)
{
    off_t result = lseek(fd, position, SEEK_SET);

    if (result != position)
    {
        if (result < 0)
        {
            perror("lseek");
        }
        fail("lseek returned an unexpected position.");
    }
}

static void check_child(pid_t pid)
{
    int status;

    if (waitpid(pid, &status, 0) < 0)
    {
        perror("waitpid");
        exit(EXIT_FAILURE);
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
    {
        fail("Child process failed.");
    }
}

static void expect_pollout(int fd, int expected, const char *description)
{
    struct pollfd pfd;
    int poll_result;

    pfd.fd = fd;
    pfd.events = POLLOUT;
    pfd.revents = 0;

    poll_result = poll(&pfd, 1, 0);

    if (poll_result < 0)
    {
        perror("poll");
        exit(EXIT_FAILURE);
    }

    if (expected)
    {
        if (poll_result == 0 || !(pfd.revents & POLLOUT))
        {
            fprintf(stderr,
                    "[FAIL] %s: expected POLLOUT, poll=%d, revents=0x%x.\n",
                    description,
                    poll_result,
                    pfd.revents);
            exit(EXIT_FAILURE);
        }
    }
    else if (pfd.revents & POLLOUT)
    {
        fprintf(stderr,
                "[FAIL] %s: POLLOUT unexpectedly set, revents=0x%x.\n",
                description,
                pfd.revents);
        exit(EXIT_FAILURE);
    }

    printf("[PASS] %s\n", description);
}

static void fill_buffer_to_test_limit(int fd)
{
    static const char full_message[] = "12345678";
    const size_t message_length = sizeof(full_message) - 1;
    ssize_t written;

    seek_to(fd, 0);

    written = write(fd, full_message, message_length);

    if (written != (ssize_t)message_length)
    {
        if (written < 0)
        {
            perror("write while filling buffer");
        }
        fail("Could not fill the buffer to TEST_LIMIT.");
    }

    expect_u32("buffer size after filling", get_size(fd), TEST_LIMIT);
    expect_pollout(fd, 0, "POLLOUT is clear when file offset is at buffer_limit");
}

static void verify_buffer(const char *expected, size_t expected_length)
{
    int verify_fd;
    char actual[BUFFER_SIZE + 1];
    ssize_t bytes_read;

    if (expected_length > BUFFER_SIZE)
    {
        fail("verify_buffer: expected data exceeds BUFFER_SIZE.");
    }

    verify_fd = open_device(O_RDONLY | O_NONBLOCK);

    /*
     * This driver implements stream-like reads: an empty non-blocking read
     * returns EAGAIN, not EOF. Use GET_SIZE to verify an expected empty
     * buffer; test the EAGAIN read behavior separately.
     */
    if (expected_length == 0)
    {
        __u32 current_size = get_size(verify_fd);

        if (current_size != 0)
        {
            fprintf(stderr,
                    "[FAIL] Expected empty buffer, GET_SIZE returned %u.\n",
                    current_size);
            close(verify_fd);
            exit(EXIT_FAILURE);
        }

        printf("[PASS] Verified empty buffer using GET_SIZE = 0.\n");

        if (close(verify_fd) < 0)
        {
            perror("close verify_fd");
            exit(EXIT_FAILURE);
        }
        return;
    }

    bytes_read = read(verify_fd, actual, BUFFER_SIZE);

    if (bytes_read < 0)
    {
        perror("verify read");
        close(verify_fd);
        exit(EXIT_FAILURE);
    }

    if ((size_t)bytes_read != expected_length)
    {
        fprintf(stderr,
                "[FAIL] Buffer length: expected %zu bytes, got %zd bytes.\n",
                expected_length,
                bytes_read);
        close(verify_fd);
        exit(EXIT_FAILURE);
    }

    actual[bytes_read] = '\0';

    if (memcmp(actual, expected, expected_length) != 0)
    {
        fprintf(stderr,
                "[FAIL] Buffer mismatch. Expected: '%.*s', got: '%s'.\n",
                (int)expected_length,
                expected,
                actual);
        close(verify_fd);
        exit(EXIT_FAILURE);
    }

    printf("[PASS] Verified buffer contents: '%s' (%zu bytes).\n",
           actual,
           expected_length);

    if (close(verify_fd) < 0)
    {
        perror("close verify_fd");
        exit(EXIT_FAILURE);
    }
}

/*
 * A timeout prevents a broken blocking-write implementation from hanging
 * the whole test. The SIGALRM handler is also used by the interruption test.
 */
static ssize_t timed_blocking_write(int fd,
                                    const void *data,
                                    size_t length,
                                    double *elapsed_seconds)
{
    struct timespec start;
    struct timespec end;
    ssize_t result;
    int saved_errno;

    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0)
    {
        perror("clock_gettime start");
        exit(EXIT_FAILURE);
    }

    signal_received = 0;
    errno = 0;
    alarm(BLOCK_TIMEOUT_SECONDS);

    result = write(fd, data, length);
    saved_errno = errno;

    alarm(0);

    if (clock_gettime(CLOCK_MONOTONIC, &end) < 0)
    {
        perror("clock_gettime end");
        exit(EXIT_FAILURE);
    }

    errno = saved_errno;
    *elapsed_seconds = (double)(end.tv_sec - start.tv_sec) +
                       (double)(end.tv_nsec - start.tv_nsec) / 1000000000.0;

    return result;
}

static ssize_t timed_blocking_read(int fd, void *data, size_t length,
                                  double *elapsed_seconds)
{
    struct timespec start, end;
    ssize_t result;
    int saved_errno;

    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0)
    {
        perror("clock_gettime start");
        exit(EXIT_FAILURE);
    }

    signal_received = 0;
    errno = 0;
    alarm(BLOCK_TIMEOUT_SECONDS);
    result = read(fd, data, length);
    saved_errno = errno;
    alarm(0);

    if (clock_gettime(CLOCK_MONOTONIC, &end) < 0)
    {
        perror("clock_gettime end");
        exit(EXIT_FAILURE);
    }

    errno = saved_errno;
    *elapsed_seconds = (double)(end.tv_sec - start.tv_sec) +
                       (double)(end.tv_nsec - start.tv_nsec) / 1000000000.0;
    return result;
}

static void expect_pollin(int fd, int expected, const char *description)
{
    struct pollfd pfd = { .fd = fd, .events = POLLIN, .revents = 0 };
    int poll_result = poll(&pfd, 1, 0);

    if (poll_result < 0)
    {
        perror("poll POLLIN");
        exit(EXIT_FAILURE);
    }
    if (expected && (poll_result == 0 || !(pfd.revents & POLLIN)))
    {
        fprintf(stderr, "[FAIL] %s: expected POLLIN, poll=%d, revents=0x%x.\n",
                description, poll_result, pfd.revents);
        exit(EXIT_FAILURE);
    }
    if (!expected && (pfd.revents & POLLIN))
    {
        fprintf(stderr, "[FAIL] %s: POLLIN unexpectedly set, revents=0x%x.\n",
                description, pfd.revents);
        exit(EXIT_FAILURE);
    }
    printf("[PASS] %s\n", description);
}

static void write_all_fd(int fd, const void *buffer, size_t length)
{
    const char *cursor = buffer;
    while (length > 0)
    {
        ssize_t n = write(fd, cursor, length);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
        {
            if (n < 0) perror("pipe write");
            fail("Could not write synchronization pipe.");
        }
        cursor += n;
        length -= (size_t)n;
    }
}

static void read_all_fd(int fd, void *buffer, size_t length)
{
    char *cursor = buffer;
    while (length > 0)
    {
        ssize_t n = read(fd, cursor, length);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
        {
            if (n < 0) perror("pipe read");
            fail("Could not read synchronization pipe.");
        }
        cursor += n;
        length -= (size_t)n;
    }
}

static int child_wait_at_gate(int ready_fd, int start_fd)
{
    const char ready = 'R';
    char start;

    if (write(ready_fd, &ready, 1) != 1)
    {
        close(ready_fd);
        close(start_fd);
        return -1;
    }
    close(ready_fd);
    if (read(start_fd, &start, 1) != 1)
    {
        close(start_fd);
        return -1;
    }
    close(start_fd);
    return 0;
}

static void release_child_group(int ready_pipe[2], int start_pipe[2],
                                const pid_t *children, size_t child_count)
{
    char ready_tokens[8];
    char start_tokens[8];
    size_t i;

    if (child_count > sizeof(ready_tokens))
        fail("release_child_group supports at most 8 children.");

    close(ready_pipe[1]);
    close(start_pipe[0]);
    read_all_fd(ready_pipe[0], ready_tokens, child_count);
    close(ready_pipe[0]);

    memset(start_tokens, 'G', child_count);
    write_all_fd(start_pipe[1], start_tokens, child_count);
    close(start_pipe[1]);

    for (i = 0; i < child_count; ++i)
        check_child(children[i]);
}

static void install_alarm_handler(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; /* Do not use SA_RESTART: the test expects EINTR. */

    if (sigaction(SIGALRM, &sa, NULL) < 0)
    {
        perror("sigaction");
        exit(EXIT_FAILURE);
    }
}

static void test_ioctl_and_limit_validation(int fd)
{
    __u32 requested_limit;
    static const char initial_data[] = "12345678";
    ssize_t result;

    printf("\n[1] IOCTL STATE AND LIMIT VALIDATION\n");

    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);

    expect_u32("initial GET_SIZE", get_size(fd), 0);
    expect_u32("initial GET_LIMIT", get_limit(fd), BUFFER_SIZE);

    expect_errno_ioctl(fd, MYDEVICE_GET_SIZE, NULL, EFAULT,
                       "GET_SIZE with NULL pointer");
    expect_errno_ioctl(fd, MYDEVICE_GET_LIMIT, NULL, EFAULT,
                       "GET_LIMIT with NULL pointer");
    expect_errno_ioctl(fd, MYDEVICE_SET_LIMIT, NULL, EFAULT,
                       "SET_LIMIT with NULL pointer");
    expect_errno_ioctl(fd, UNKNOWN_IOCTL, NULL, ENOTTY,
                       "unknown ioctl command");

    expect_set_limit_errno(fd, 0, EINVAL,
                           "SET_LIMIT(0) must be rejected");
    expect_set_limit_errno(fd, BUFFER_SIZE + 1, EINVAL,
                           "SET_LIMIT(BUFFER_SIZE + 1) must be rejected");
    expect_u32("GET_LIMIT unchanged after invalid requests",
               get_limit(fd), BUFFER_SIZE);

    seek_to(fd, 0);
    result = write(fd, initial_data, sizeof(initial_data) - 1);

    if (result != (ssize_t)(sizeof(initial_data) - 1))
    {
        if (result < 0)
        {
            perror("write for SET_LIMIT/EBUSY test");
        }
        fail("Could not write initial data for SET_LIMIT/EBUSY test.");
    }

    expect_u32("GET_SIZE after writing 8 bytes", get_size(fd), 8);

    requested_limit = 7;
    expect_set_limit_errno(fd, requested_limit, EBUSY,
                           "SET_LIMIT below current buffer_size");
    expect_u32("GET_LIMIT unchanged after EBUSY", get_limit(fd), BUFFER_SIZE);
    expect_u32("GET_SIZE unchanged after EBUSY", get_size(fd), 8);

    /* Setting the limit equal to the current size must be allowed. */
    set_limit(fd, 8);
    expect_u32("SET_LIMIT equal to buffer_size", get_limit(fd), 8);

    clear_device(fd);
    expect_u32("GET_SIZE after CLEAR", get_size(fd), 0);
    expect_u32("GET_LIMIT is preserved by CLEAR", get_limit(fd), 8);

    /* Once the data is cleared, reducing the limit is allowed. */
    set_limit(fd, 7);
    expect_u32("SET_LIMIT(7) after CLEAR", get_limit(fd), 7);

    /* The physical maximum remains legal. */
    set_limit(fd, BUFFER_SIZE);
    expect_u32("SET_LIMIT(BUFFER_SIZE)", get_limit(fd), BUFFER_SIZE);

    clear_device(fd);
    printf("[PASS] IOCTL commands and SET_LIMIT boundary checks completed.\n");
}

static void test_read_write_semantics(int fd)
{
    int read_fd;
    char read_buffer[16];
    ssize_t result;
    static const char message[] = "HELLO";

    printf("\n[2] READ/WRITE, OFFSETS, EOF AND GET_SIZE\n");

    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
    seek_to(fd, 0);

    result = write(fd, message, 0);
    if (result != 0)
    {
        fail("Zero-length write should return 0.");
    }

    expect_u32("GET_SIZE after zero-length write", get_size(fd), 0);

    result = write(fd, message, sizeof(message) - 1);
    if (result != (ssize_t)(sizeof(message) - 1))
    {
        if (result < 0)
        {
            perror("write HELLO");
        }
        fail("Could not write HELLO.");
    }

    expect_u32("GET_SIZE after writing HELLO", get_size(fd), 5);
    verify_buffer(message, sizeof(message) - 1);

    read_fd = open_device(O_RDONLY | O_NONBLOCK);

    result = read(read_fd, read_buffer, 0);
    if (result != 0)
    {
        close(read_fd);
        fail("Zero-length read should return 0.");
    }

    result = read(read_fd, read_buffer, 2);
    if (result != 2 || memcmp(read_buffer, "HE", 2) != 0)
    {
        close(read_fd);
        fail("First read should return 'HE' (2 bytes).");
    }
    printf("[PASS] First read returned 'HE'.\n");

    result = read(read_fd, read_buffer, sizeof(read_buffer));
    if (result != 3 || memcmp(read_buffer, "LLO", 3) != 0)
    {
        close(read_fd);
        fail("Second read should return 'LLO' (3 bytes).");
    }
    printf("[PASS] Second read returned 'LLO'.\n");

    result = read(read_fd, read_buffer, sizeof(read_buffer));
    if (result != 0)
    {
        close(read_fd);
        fail("Read at EOF should return 0.");
    }
    printf("[PASS] Read at EOF returned 0.\n");

    /* Reading must not change the amount of data stored in the device. */
    expect_u32("GET_SIZE after reading all data", get_size(fd), 5);

    seek_to(read_fd, 1);
    result = read(read_fd, read_buffer, 3);
    if (result != 3 || memcmp(read_buffer, "ELL", 3) != 0)
    {
        close(read_fd);
        fail("lseek/read should return 'ELL' from offset 1.");
    }
    printf("[PASS] lseek to offset 1 and read returned 'ELL'.\n");

    errno = 0;
    if (lseek(read_fd, -1, SEEK_SET) != (off_t)-1 || errno != EINVAL)
    {
        close(read_fd);
        fail("Negative lseek should fail with EINVAL.");
    }
    printf("[PASS] Negative lseek was rejected with EINVAL.\n");

    if (close(read_fd) < 0)
    {
        perror("close read_fd");
        exit(EXIT_FAILURE);
    }

    clear_device(fd);
    expect_u32("GET_SIZE after clearing HELLO", get_size(fd), 0);
    expect_u32("GET_LIMIT remains at physical maximum", get_limit(fd), BUFFER_SIZE);
    verify_buffer("", 0);

    read_fd = open_device(O_RDONLY | O_NONBLOCK);
    errno = 0;
    result = read(read_fd, read_buffer, sizeof(read_buffer));
    if (result != -1 || (errno != EAGAIN && errno != EWOULDBLOCK))
    {
        fprintf(stderr,
                "[FAIL] Empty non-blocking read: expected -1/EAGAIN, "
                "got result=%zd, errno=%d (%s).\n",
                result,
                errno,
                errno ? strerror(errno) : "no error");
        close(read_fd);
        exit(EXIT_FAILURE);
    }
    printf("[PASS] Empty non-blocking read returned EAGAIN.\n");

    close(read_fd);

    printf("[PASS] Read/write, file offsets, EOF and CLEAR semantics completed.\n");
}

static void test_partial_nonblocking_write(int fd)
{
    int write_fd;
    static const char data[] = "ABCDEFGHIJKLMNOPQRSTUVWX";
    const size_t requested = sizeof(data) - 1;
    const size_t expected_written = 16;
    ssize_t result;

    printf("\n[3] PARTIAL NON-BLOCKING WRITE\n");

    clear_device(fd);
    set_limit(fd, expected_written);

    write_fd = open_device(O_WRONLY | O_NONBLOCK);
    seek_to(write_fd, 0);

    result = write(write_fd, data, requested);
    if (result != (ssize_t)expected_written)
    {
        fprintf(stderr,
                "[FAIL] Expected partial write of %zu bytes, got %zd. errno=%d (%s).\n",
                expected_written,
                result,
                errno,
                strerror(errno));
        close(write_fd);
        exit(EXIT_FAILURE);
    }

    printf("[PASS] Requested %zu bytes; non-blocking write returned %zd bytes.\n",
           requested,
           result);

    expect_u32("GET_SIZE after partial write", get_size(fd), expected_written);
    expect_u32("GET_LIMIT after partial write", get_limit(fd), expected_written);
    verify_buffer(data, expected_written);

    errno = 0;
    result = write(write_fd, "Z", 1);
    if (result != -1 || errno != EAGAIN)
    {
        fprintf(stderr,
                "[FAIL] Write at full limit should return EAGAIN; got %zd, errno=%d (%s).\n",
                result,
                errno,
                errno ? strerror(errno) : "no error");
        close(write_fd);
        exit(EXIT_FAILURE);
    }
    printf("[PASS] Additional non-blocking write at full limit returned EAGAIN.\n");

    close(write_fd);
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_poll_wakeup_after_limit_increase(int fd)
{
    int poll_fd;
    struct pollfd pfd;
    pid_t pid;
    int poll_result;

    printf("\n[4] POLL READINESS AND WAKEUP AFTER SET_LIMIT\n");

    clear_device(fd);
    set_limit(fd, TEST_LIMIT);
    fill_buffer_to_test_limit(fd);

    poll_fd = open_device(O_WRONLY | O_NONBLOCK);
    seek_to(poll_fd, TEST_LIMIT);
    expect_pollout(poll_fd, 0, "poll reports not writable at the current limit");

    pid = fork();
    if (pid < 0)
    {
        perror("fork for poll wakeup");
        close(poll_fd);
        exit(EXIT_FAILURE);
    }

    if (pid == 0)
    {
        int child_fd;
        __u32 new_limit = 16;

        sleep(1);
        child_fd = open(DEVICE_PATH, O_RDWR);
        if (child_fd < 0)
        {
            perror("[Poll child] open");
            _exit(EXIT_FAILURE);
        }

        printf("[Poll child] Increasing limit to %u.\n", new_limit);
        if (ioctl(child_fd, MYDEVICE_SET_LIMIT, &new_limit) < 0)
        {
            perror("[Poll child] MYDEVICE_SET_LIMIT");
            close(child_fd);
            _exit(EXIT_FAILURE);
        }

        close(child_fd);
        _exit(EXIT_SUCCESS);
    }

    pfd.fd = poll_fd;
    pfd.events = POLLOUT;
    pfd.revents = 0;

    poll_result = poll(&pfd, 1, POLL_TIMEOUT_MS);
    check_child(pid);

    if (poll_result <= 0 || !(pfd.revents & POLLOUT))
    {
        fprintf(stderr,
                "[FAIL] poll did not wake with POLLOUT after SET_LIMIT; "
                "result=%d, revents=0x%x.\n",
                poll_result,
                pfd.revents);
        close(poll_fd);
        exit(EXIT_FAILURE);
    }

    printf("[PASS] poll woke after SET_LIMIT and reported POLLOUT.\n");
    expect_u32("GET_LIMIT after poll wakeup", get_limit(fd), 16);

    close(poll_fd);
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_blocking_write_after_limit_increase(int fd)
{
    static const char extension[] = "ABCD";
    static const char expected[] = "12345678ABCD";
    pid_t pid;
    ssize_t bytes_written;
    double elapsed_seconds;

    printf("\n[5] BLOCKING WRITE AFTER SET_LIMIT\n");

    clear_device(fd);
    set_limit(fd, TEST_LIMIT);
    fill_buffer_to_test_limit(fd);

    pid = fork();
    if (pid < 0)
    {
        perror("fork for blocking SET_LIMIT test");
        exit(EXIT_FAILURE);
    }

    if (pid == 0)
    {
        int child_fd;
        __u32 new_limit = 16;

        sleep(1);
        child_fd = open(DEVICE_PATH, O_RDWR);
        if (child_fd < 0)
        {
            perror("[Child] open");
            _exit(EXIT_FAILURE);
        }

        printf("[Child] Increasing buffer limit to %u.\n", new_limit);
        if (ioctl(child_fd, MYDEVICE_SET_LIMIT, &new_limit) < 0)
        {
            perror("[Child] MYDEVICE_SET_LIMIT");
            close(child_fd);
            _exit(EXIT_FAILURE);
        }

        close(child_fd);
        _exit(EXIT_SUCCESS);
    }

    printf("[Parent] Buffer is full. Calling blocking write()...\n");
    bytes_written = timed_blocking_write(
        fd, extension, sizeof(extension) - 1, &elapsed_seconds);

    check_child(pid);

    if (bytes_written != (ssize_t)(sizeof(extension) - 1))
    {
        if (bytes_written < 0)
        {
            perror("[Parent] blocking write after SET_LIMIT");
        }
        fail("Blocking write did not complete after SET_LIMIT.");
    }

    if (elapsed_seconds < 0.5)
    {
        fail("SET_LIMIT test did not spend time blocked in write().");
    }

    printf("[PASS] Writer blocked for %.2f s, woke after SET_LIMIT, and wrote %zd bytes.\n",
           elapsed_seconds,
           bytes_written);

    expect_u32("GET_LIMIT after blocking wakeup", get_limit(fd), 16);
    expect_u32("GET_SIZE after blocking wakeup", get_size(fd), 12);
    verify_buffer(expected, sizeof(expected) - 1);

    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_nonblocking_write_at_full_limit(int fd)
{
    int test_fd;
    ssize_t result;

    printf("\n[6] NON-BLOCKING WRITE AT FULL LIMIT\n");

    clear_device(fd);
    set_limit(fd, TEST_LIMIT);
    fill_buffer_to_test_limit(fd);

    test_fd = open_device(O_WRONLY | O_NONBLOCK);
    seek_to(test_fd, TEST_LIMIT);

    errno = 0;
    result = write(test_fd, "X", 1);

    if (result != -1 || errno != EAGAIN)
    {
        fprintf(stderr,
                "[FAIL] Expected EAGAIN, got result=%zd, errno=%d (%s).\n",
                result,
                errno,
                errno ? strerror(errno) : "no error");
        close(test_fd);
        exit(EXIT_FAILURE);
    }

    printf("[PASS] Non-blocking write returned EAGAIN at full limit.\n");
    expect_u32("GET_SIZE remains 8 after rejected write", get_size(fd), 8);
    verify_buffer("12345678", 8);

    close(test_fd);
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_signal_interruption(int fd)
{
    ssize_t bytes_written;
    int saved_errno;

    printf("\n[7] SIGNAL INTERRUPTION OF BLOCKING WRITE\n");

    clear_device(fd);
    set_limit(fd, TEST_LIMIT);
    fill_buffer_to_test_limit(fd);

    printf("[Parent] Setting alarm for 2 seconds.\n");
    signal_received = 0;
    errno = 0;
    alarm(2);

    printf("[Parent] Calling blocking write()...\n");
    bytes_written = write(fd, "S", 1);
    saved_errno = errno;
    alarm(0);
    errno = saved_errno;

    if (bytes_written < 0 && errno == EINTR && signal_received)
    {
        printf("[PASS] Blocking write was interrupted by SIGALRM and returned EINTR.\n");
    }
    else
    {
        fprintf(stderr,
                "[FAIL] Expected EINTR, got result=%zd, errno=%d (%s), signal_received=%d.\n",
                bytes_written,
                errno,
                errno ? strerror(errno) : "no error",
                (int)signal_received);
        exit(EXIT_FAILURE);
    }

    expect_u32("GET_SIZE unchanged after interrupted write", get_size(fd), 8);
    verify_buffer("12345678", 8);

    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_clear_wakes_blocked_writer(int fd)
{
    static const char after_clear[] = "RESET";
    pid_t pid;
    ssize_t bytes_written;
    double elapsed_seconds;

    printf("\n[8] CLEAR WHILE WRITER IS WAITING\n");

    clear_device(fd);
    set_limit(fd, TEST_LIMIT);
    fill_buffer_to_test_limit(fd);

    pid = fork();
    if (pid < 0)
    {
        perror("fork for CLEAR wakeup test");
        exit(EXIT_FAILURE);
    }

    if (pid == 0)
    {
        int child_fd;

        sleep(1);
        child_fd = open(DEVICE_PATH, O_RDWR);
        if (child_fd < 0)
        {
            perror("[Child] open");
            _exit(EXIT_FAILURE);
        }

        printf("[Child] Calling CLEAR...\n");
        if (ioctl(child_fd, MYDEVICE_CLEAR) < 0)
        {
            perror("[Child] MYDEVICE_CLEAR");
            close(child_fd);
            _exit(EXIT_FAILURE);
        }

        printf("[Child] Buffer cleared; blocked writer should wake.\n");
        close(child_fd);
        _exit(EXIT_SUCCESS);
    }

    printf("[Parent] Buffer is full. Calling blocking write()...\n");
    bytes_written = timed_blocking_write(
        fd, after_clear, sizeof(after_clear) - 1, &elapsed_seconds);

    check_child(pid);

    if (bytes_written != (ssize_t)(sizeof(after_clear) - 1))
    {
        if (bytes_written < 0)
        {
            perror("[Parent] blocking write after CLEAR");
        }
        fail("Blocking writer did not continue after CLEAR.");
    }

    if (elapsed_seconds < 0.5)
    {
        fail("CLEAR test did not spend time blocked in write().");
    }

    printf("[PASS] Writer blocked for %.2f s, woke after CLEAR, and wrote %zd bytes.\n",
           elapsed_seconds,
           bytes_written);

    expect_u32("GET_SIZE after CLEAR and rewrite", get_size(fd),
               sizeof(after_clear) - 1);
    expect_u32("CLEAR preserves buffer_limit", get_limit(fd), TEST_LIMIT);
    verify_buffer(after_clear, sizeof(after_clear) - 1);

    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_invalid_userspace_buffers(int fd)
{
    int read_fd;
    char first_byte = '\0';
    volatile uintptr_t invalid_address = 1;
    ssize_t result;

    printf("\n[9] INVALID USERSPACE POINTERS FOR READ/WRITE\n");
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
    seek_to(fd, 0);

    errno = 0;
    result = write(fd, (const void *)invalid_address, 4);
    if (result != -1 || errno != EFAULT)
    {
        fprintf(stderr,
                "[FAIL] write with invalid source pointer: expected EFAULT, "
                "got result=%zd, errno=%d (%s).\n",
                result, errno, errno ? strerror(errno) : "no error");
        exit(EXIT_FAILURE);
    }
    printf("[PASS] write with invalid source pointer returned EFAULT.\n");
    expect_u32("GET_SIZE unchanged after invalid write", get_size(fd), 0);
    if (lseek(fd, 0, SEEK_CUR) != 0)
        fail("Failed write with invalid pointer changed the file offset.");
    printf("[PASS] Failed write did not advance file offset.\n");

    result = write(fd, "GOOD", 4);
    if (result != 4)
    {
        if (result < 0) perror("valid write after invalid pointer");
        fail("Valid write after invalid-pointer test failed.");
    }

    read_fd = open_device(O_RDONLY | O_NONBLOCK);
    errno = 0;
    result = read(read_fd, (void *)invalid_address, 1);
    if (result != -1 || errno != EFAULT)
    {
        fprintf(stderr,
                "[FAIL] read with invalid destination pointer: expected EFAULT, "
                "got result=%zd, errno=%d (%s).\n",
                result, errno, errno ? strerror(errno) : "no error");
        close(read_fd);
        exit(EXIT_FAILURE);
    }
    printf("[PASS] read with invalid destination pointer returned EFAULT.\n");

    result = read(read_fd, &first_byte, 1);
    if (result != 1 || first_byte != 'G')
    {
        close(read_fd);
        fail("Failed read with invalid pointer advanced the file offset.");
    }
    printf("[PASS] Failed read did not advance file offset.\n");
    expect_u32("GET_SIZE after invalid-pointer tests", get_size(fd), 4);
    verify_buffer("GOOD", 4);

    if (close(read_fd) < 0)
    {
        perror("close invalid-pointer read_fd");
        exit(EXIT_FAILURE);
    }
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_blocking_read_wakeup_after_write(int fd)
{
    static const char message[] = "WAKE";
    char received[sizeof(message)] = {0};
    int read_fd;
    pid_t pid;
    ssize_t bytes_read;
    double elapsed_seconds;

    printf("\n[10] BLOCKING READ WAKEUP AFTER WRITE\n");
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
    read_fd = open_device(O_RDONLY);

    pid = fork();
    if (pid < 0)
    {
        perror("fork for blocking read wakeup");
        close(read_fd);
        exit(EXIT_FAILURE);
    }
    if (pid == 0)
    {
        int write_fd;
        ssize_t written;
        sleep(1);
        write_fd = open(DEVICE_PATH, O_WRONLY);
        if (write_fd < 0)
        {
            perror("[Read-wakeup child] open");
            _exit(EXIT_FAILURE);
        }
        written = write(write_fd, message, sizeof(message) - 1);
        close(write_fd);
        _exit(written == (ssize_t)(sizeof(message) - 1) ? EXIT_SUCCESS : EXIT_FAILURE);
    }

    printf("[Parent] Buffer is empty. Calling blocking read()...\n");
    bytes_read = timed_blocking_read(read_fd, received, sizeof(message) - 1,
                                     &elapsed_seconds);
    check_child(pid);

    if (bytes_read != (ssize_t)(sizeof(message) - 1) ||
        memcmp(received, message, sizeof(message) - 1) != 0)
    {
        if (bytes_read < 0) perror("[Parent] blocking read after write");
        close(read_fd);
        fail("Blocking read did not return the data written by the child.");
    }
    if (elapsed_seconds < 0.5)
    {
        close(read_fd);
        fail("Blocking read did not spend time waiting for data.");
    }

    printf("[PASS] Reader blocked for %.2f s, woke after write, and read '%.*s'.\n",
           elapsed_seconds, (int)bytes_read, received);
    expect_u32("GET_SIZE after blocking read wakeup", get_size(fd), 4);
    verify_buffer(message, sizeof(message) - 1);
    close(read_fd);
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_signal_interruption_of_blocking_read(int fd)
{
    int read_fd;
    char character;
    ssize_t result;
    int saved_errno;

    printf("\n[11] SIGNAL INTERRUPTION OF BLOCKING READ\n");
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
    read_fd = open_device(O_RDONLY);

    signal_received = 0;
    errno = 0;
    alarm(2);
    printf("[Parent] Calling blocking read() on an empty buffer...\n");
    result = read(read_fd, &character, 1);
    saved_errno = errno;
    alarm(0);
    errno = saved_errno;

    if (result != -1 || errno != EINTR || !signal_received)
    {
        fprintf(stderr,
                "[FAIL] Expected blocking read to return EINTR; got result=%zd, "
                "errno=%d (%s), signal_received=%d.\n",
                result, errno, errno ? strerror(errno) : "no error",
                (int)signal_received);
        close(read_fd);
        exit(EXIT_FAILURE);
    }
    printf("[PASS] Blocking read was interrupted by SIGALRM and returned EINTR.\n");
    expect_u32("GET_SIZE remains zero after interrupted read", get_size(fd), 0);

    close(read_fd);
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_pollin_wakeup_after_write(int fd)
{
    static const char message[] = "POLLIN";
    int read_fd;
    struct pollfd pfd;
    pid_t pid;
    int poll_result;
    char received[sizeof(message)] = {0};
    ssize_t bytes_read;

    printf("\n[12] POLLIN READINESS AND WAKEUP AFTER WRITE\n");
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
    read_fd = open_device(O_RDONLY | O_NONBLOCK);
    expect_pollin(read_fd, 0, "POLLIN is clear while the buffer is empty");

    pid = fork();
    if (pid < 0)
    {
        perror("fork for POLLIN wakeup");
        close(read_fd);
        exit(EXIT_FAILURE);
    }
    if (pid == 0)
    {
        int write_fd;
        ssize_t written;
        sleep(1);
        write_fd = open(DEVICE_PATH, O_WRONLY);
        if (write_fd < 0)
        {
            perror("[POLLIN child] open");
            _exit(EXIT_FAILURE);
        }
        written = write(write_fd, message, sizeof(message) - 1);
        close(write_fd);
        _exit(written == (ssize_t)(sizeof(message) - 1) ? EXIT_SUCCESS : EXIT_FAILURE);
    }

    pfd.fd = read_fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    poll_result = poll(&pfd, 1, POLL_TIMEOUT_MS);
    check_child(pid);

    if (poll_result <= 0 || !(pfd.revents & POLLIN))
    {
        fprintf(stderr,
                "[FAIL] poll did not wake with POLLIN after write; result=%d, "
                "revents=0x%x.\n",
                poll_result, pfd.revents);
        close(read_fd);
        exit(EXIT_FAILURE);
    }
    printf("[PASS] poll woke after write and reported POLLIN.\n");

    bytes_read = read(read_fd, received, sizeof(message) - 1);
    if (bytes_read != (ssize_t)(sizeof(message) - 1) ||
        memcmp(received, message, sizeof(message) - 1) != 0)
    {
        close(read_fd);
        fail("POLLIN wakeup was reported, but expected data could not be read.");
    }
    printf("[PASS] Read data after POLLIN wakeup: '%.*s'.\n",
           (int)bytes_read, received);
    expect_pollin(read_fd, 0, "POLLIN is clear after reading to EOF");
    expect_u32("GET_SIZE after POLLIN test", get_size(fd),
               sizeof(message) - 1);

    close(read_fd);
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
}

static void test_concurrent_multiprocess_access(int fd)
{
    enum { WRITER_COUNT = 4, RECORD_SIZE = 8, REGION_STRIDE = 16 };
    static const char records[WRITER_COUNT][RECORD_SIZE + 1] = {
        "PROC0001", "PROC0002", "PROC0003", "PROC0004"
    };
    pid_t children[WRITER_COUNT];
    int ready_pipe[2];
    int start_pipe[2];
    char expected[WRITER_COUNT * REGION_STRIDE + 1];
    size_t i;
    ssize_t result;

    printf("\n[13] CONCURRENT MULTIPROCESS ACCESS\n");

    /* Phase A: separate open file descriptions write disjoint buffer regions. */
    clear_device(fd);
    set_limit(fd, WRITER_COUNT * REGION_STRIDE);
    memset(expected, '.', WRITER_COUNT * REGION_STRIDE);
    expected[WRITER_COUNT * REGION_STRIDE] = '\0';
    seek_to(fd, 0);
    result = write(fd, expected, WRITER_COUNT * REGION_STRIDE);
    if (result != WRITER_COUNT * REGION_STRIDE)
        fail("Could not initialize buffer for concurrent region-write test.");

    for (i = 0; i < WRITER_COUNT; ++i)
        memcpy(expected + i * REGION_STRIDE, records[i], RECORD_SIZE);

    if (pipe(ready_pipe) < 0 || pipe(start_pipe) < 0)
    {
        perror("pipe for concurrent region writes");
        exit(EXIT_FAILURE);
    }

    for (i = 0; i < WRITER_COUNT; ++i)
    {
        children[i] = fork();
        if (children[i] < 0)
        {
            perror("fork for concurrent region writes");
            exit(EXIT_FAILURE);
        }
        if (children[i] == 0)
        {
            int child_fd;
            off_t position = (off_t)(i * REGION_STRIDE);
            close(ready_pipe[0]);
            close(start_pipe[1]);

            if (child_wait_at_gate(ready_pipe[1], start_pipe[0]) < 0)
                _exit(EXIT_FAILURE);

            child_fd = open(DEVICE_PATH, O_WRONLY);
            if (child_fd < 0)
                _exit(EXIT_FAILURE);
            if (lseek(child_fd, position, SEEK_SET) != position)
            {
                close(child_fd);
                _exit(EXIT_FAILURE);
            }
            result = write(child_fd, records[i], RECORD_SIZE);
            close(child_fd);
            _exit(result == RECORD_SIZE ? EXIT_SUCCESS : EXIT_FAILURE);
        }
    }

    release_child_group(ready_pipe, start_pipe, children, WRITER_COUNT);
    expect_u32("GET_SIZE after concurrent region writes",
               get_size(fd), WRITER_COUNT * REGION_STRIDE);
    verify_buffer(expected, WRITER_COUNT * REGION_STRIDE);
    printf("[PASS] Independent processes wrote separate regions without corruption.\n");

    /* Phase B: all children share the same open file description and f_pos. */
    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
    seek_to(fd, 0);

    if (pipe(ready_pipe) < 0 || pipe(start_pipe) < 0)
    {
        perror("pipe for concurrent shared-offset writes");
        exit(EXIT_FAILURE);
    }

    for (i = 0; i < WRITER_COUNT; ++i)
    {
        children[i] = fork();
        if (children[i] < 0)
        {
            perror("fork for concurrent shared-offset writes");
            exit(EXIT_FAILURE);
        }
        if (children[i] == 0)
        {
            close(ready_pipe[0]);
            close(start_pipe[1]);
            if (child_wait_at_gate(ready_pipe[1], start_pipe[0]) < 0)
                _exit(EXIT_FAILURE);
            result = write(fd, records[i], RECORD_SIZE);
            _exit(result == RECORD_SIZE ? EXIT_SUCCESS : EXIT_FAILURE);
        }
    }

    release_child_group(ready_pipe, start_pipe, children, WRITER_COUNT);

    if (lseek(fd, 0, SEEK_CUR) != WRITER_COUNT * RECORD_SIZE)
        fail("Shared file offset is incorrect after concurrent process writes.");
    expect_u32("GET_SIZE after concurrent shared-offset writes",
               get_size(fd), WRITER_COUNT * RECORD_SIZE);

    {
        int verify_fd = open_device(O_RDONLY | O_NONBLOCK);
        char actual[WRITER_COUNT * RECORD_SIZE];
        int seen[WRITER_COUNT] = {0};
        ssize_t bytes_read = read(verify_fd, actual, sizeof(actual));
        size_t slot;

        if (bytes_read != (ssize_t)sizeof(actual))
        {
            close(verify_fd);
            fail("Concurrent shared-offset writes produced an unexpected length.");
        }

        for (slot = 0; slot < WRITER_COUNT; ++slot)
        {
            size_t record_index;
            int found = 0;
            for (record_index = 0; record_index < WRITER_COUNT; ++record_index)
            {
                if (memcmp(actual + slot * RECORD_SIZE,
                           records[record_index], RECORD_SIZE) == 0)
                {
                    if (seen[record_index])
                    {
                        close(verify_fd);
                        fail("A concurrent writer record appeared more than once.");
                    }
                    seen[record_index] = 1;
                    found = 1;
                    break;
                }
            }
            if (!found)
            {
                close(verify_fd);
                fail("Concurrent writes overlapped or corrupted a record.");
            }
        }
        close(verify_fd);
    }

    printf("[PASS] Shared file offset advanced by four records without overlap.\n");
    printf("[PASS] All concurrent writer records are present exactly once.\n");

    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
    seek_to(fd, 0);
}

int main(void)
{
    int fd;

    /* Make parent/child diagnostic messages visible before _exit(). */
    setvbuf(stdout, NULL, _IONBF, 0);
    install_alarm_handler();

    printf("\n=============================================\n");
    printf(" CHARACTER DEVICE DRIVER - EXTENDED TESTS\n");
    printf("=============================================\n");

    fd = open_device(O_RDWR);

    test_ioctl_and_limit_validation(fd);
    test_read_write_semantics(fd);
    test_partial_nonblocking_write(fd);
    test_poll_wakeup_after_limit_increase(fd);
    test_blocking_write_after_limit_increase(fd);
    test_nonblocking_write_at_full_limit(fd);
    test_signal_interruption(fd);
    test_clear_wakes_blocked_writer(fd);
    test_invalid_userspace_buffers(fd);
    test_blocking_read_wakeup_after_write(fd);
    test_signal_interruption_of_blocking_read(fd);
    test_pollin_wakeup_after_write(fd);
    test_concurrent_multiprocess_access(fd);

    printf("\n[14] FINAL CLEANUP\n");

    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);
    expect_u32("final GET_SIZE", get_size(fd), 0);
    expect_u32("final GET_LIMIT", get_limit(fd), BUFFER_SIZE);

    if (close(fd) < 0)
    {
        perror("close main fd");
        return EXIT_FAILURE;
    }

    printf("[PASS] Device closed successfully.\n");

    printf("\n=============================================\n");
    printf(" ALL CHARACTER DEVICE TESTS PASSED\n");
    printf("=============================================\n");

    return EXIT_SUCCESS;
}
