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

// MYCHARDEV
#include "mychardev_ioctl.h"

#define DEVICE_PATH "/dev/mydevice"
#define BUFFER_SIZE 256
#define TEST_LIMIT 8
#define BLOCK_TIMEOUT_SECONDS 5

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
        perror("open");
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

static void seek_to(int fd, off_t position)
{
    if (lseek(fd, position, SEEK_SET) != position)
    {
        perror("lseek");
        exit(EXIT_FAILURE);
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

/*
 * Make sure POLLOUT is not reported when this file descriptor is already
 * positioned at buffer_limit. This also confirms the test setup is full.
 */
static void expect_not_writable(int fd)
{
    struct pollfd pfd;
    int poll_ret;

    pfd.fd = fd;
    pfd.events = POLLOUT;
    pfd.revents = 0;

    poll_ret = poll(&pfd, 1, 0);

    if (poll_ret < 0)
    {
        perror("poll");
        exit(EXIT_FAILURE);
    }

    if (poll_ret != 0 || (pfd.revents & POLLOUT))
    {
        fail("Device unexpectedly reports POLLOUT at buffer_limit.");
    }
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

    expect_not_writable(fd);
}

static void verify_buffer(const char *expected,
                          size_t expected_length)
{
    int verify_fd;
    char actual[BUFFER_SIZE + 1];
    ssize_t bytes_read;

    verify_fd = open_device(O_RDONLY | O_NONBLOCK);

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
                "[FAIL] Expected %zu bytes, got %zd bytes.\n",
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

    printf("[PASS] Verified buffer contents: %s\n", actual);
    close(verify_fd);
}

/*
 * A five-second alarm prevents a broken blocking-write implementation
 * from hanging the test indefinitely. The same handler is used by the
 * dedicated signal-interruption test below.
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
        perror("clock_gettime");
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
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }

    errno = saved_errno;
    *elapsed_seconds = (double)(end.tv_sec - start.tv_sec) +
                       (double)(end.tv_nsec - start.tv_nsec) / 1000000000.0;

    return result;
}

static void install_alarm_handler(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; /* Do not use SA_RESTART. */

    if (sigaction(SIGALRM, &sa, NULL) < 0)
    {
        perror("sigaction");
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    int fd;
    int test_fd;
    ssize_t bytes_written;
    double elapsed_seconds;
    pid_t pid;

    static const char extension[] = "ABCD";
    static const char expected_after_limit[] = "12345678ABCD";
    static const char after_clear[] = "RESET";

    /* Make parent/child diagnostic messages visible before _exit(). */
    setvbuf(stdout, NULL, _IONBF, 0);

    install_alarm_handler();

    printf("\n========================================\n");
    printf(" CHARACTER DEVICE BLOCKING WRITE TEST\n");
    printf("========================================\n");

    fd = open_device(O_RDWR);

    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);

    printf("\n[1] BLOCKING WRITE AFTER SET_LIMIT\n");

    clear_device(fd);
    set_limit(fd, TEST_LIMIT);
    fill_buffer_to_test_limit(fd);

    pid = fork();

    if (pid < 0)
    {
        perror("fork");
        close(fd);
        return EXIT_FAILURE;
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

    verify_buffer(expected_after_limit,
                  sizeof(expected_after_limit) - 1);

    printf("\n[2] NON-BLOCKING WRITE\n");

    clear_device(fd);
    set_limit(fd, TEST_LIMIT);
    fill_buffer_to_test_limit(fd);

    test_fd = open_device(O_WRONLY | O_NONBLOCK);
    seek_to(test_fd, TEST_LIMIT);

    errno = 0;
    bytes_written = write(test_fd, "X", 1);

    if (bytes_written < 0 && errno == EAGAIN)
    {
        printf("[PASS] Non-blocking write returned EAGAIN.\n");
    }
    else
    {
        fprintf(stderr,
                "[FAIL] Expected EAGAIN, got %zd (errno=%d).\n",
                bytes_written,
                errno);
        close(test_fd);
        close(fd);
        return EXIT_FAILURE;
    }

    close(test_fd);

    printf("\n[3] SIGNAL INTERRUPTION\n");

    clear_device(fd);
    set_limit(fd, TEST_LIMIT);
    fill_buffer_to_test_limit(fd);

    printf("[Parent] Setting alarm for 2 seconds.\n");
    signal_received = 0;
    errno = 0;
    alarm(2);

    printf("[Parent] Calling blocking write()...\n");
    bytes_written = write(fd, "S", 1);
    {
        int saved_errno = errno;
        alarm(0);
        errno = saved_errno;
    }

    if (bytes_written < 0 && errno == EINTR && signal_received)
    {
        printf("[PASS] Blocking write interrupted by signal.\n");
    }
    else
    {
        fprintf(stderr,
                "[FAIL] Expected EINTR, got %zd (errno=%d, signal_received=%d).\n",
                bytes_written,
                errno,
                (int)signal_received);
        close(fd);
        return EXIT_FAILURE;
    }

    printf("\n[4] CLEAR WHILE WRITER IS WAITING\n");

    clear_device(fd);
    set_limit(fd, TEST_LIMIT);
    fill_buffer_to_test_limit(fd);

    pid = fork();

    if (pid < 0)
    {
        perror("fork");
        close(fd);
        return EXIT_FAILURE;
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

        printf("[Child] Buffer cleared. Writer should wake and restart at offset 0.\n");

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

    verify_buffer(after_clear, sizeof(after_clear) - 1);

    printf("\n[5] FINAL CLEANUP\n");

    clear_device(fd);
    set_limit(fd, BUFFER_SIZE);

    if (close(fd) < 0)
    {
        perror("close");
        return EXIT_FAILURE;
    }

    printf("[PASS] Device closed successfully.\n");

    printf("\n========================================\n");
    printf(" ALL BLOCKING WRITE TESTS COMPLETED\n");
    printf("========================================\n");

    return EXIT_SUCCESS;
}
