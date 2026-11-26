// LINUX
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>

#include <poll.h>
#include <errno.h>

#include <signal.h>
#include <stdint.h>

// MYCHARDEV
#include "mychardev_ioctl.h"

#define DEVICE_PATH "/dev/mydevice"
#define BUFFER_SIZE 256

static volatile sig_atomic_t signal_received = 0;

static void signal_handler(int signo)
{
    (void)signo;
    signal_received = 1;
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
        printf("[FAIL] Child process failed.\n");
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    int fd;
    int test_fd;

    char buffer[BUFFER_SIZE];

    ssize_t bytes_written;
    ssize_t bytes_read;

    const char message[] = "Hello from userspace via ARM64!\n";

    printf("\n========================================\n");
    printf(" CHARACTER DEVICE BLOCKING READ TEST\n");
    printf("========================================\n");

    /*
     * OPEN DEVICE
     */

    fd = open(DEVICE_PATH, O_RDWR);

    if (fd < 0)
    {
        perror("open");
        return EXIT_FAILURE;
    }

    printf("\n[1] Device opened successfully.\n");

    clear_device(fd);

    /*
     * INITIAL WRITE / READ TEST
     */

    printf("\n[2] INITIAL WRITE / READ\n");

    __u32 current_buffer_size;

    if (ioctl(fd, MYDEVICE_GET_SIZE, &current_buffer_size) < 0)
    {
        perror("GET_SIZE");
        return EXIT_FAILURE;
    }

    printf("Initial buffer size: %u\n", current_buffer_size);

    bytes_written = write(fd, message, strlen(message));

    if (bytes_written < 0)
    {
        perror("write");
        return EXIT_FAILURE;
    }

    printf("[PASS] Wrote %zd bytes.\n", bytes_written);

    if (lseek(fd, 0, SEEK_SET) < 0)
    {
        perror("lseek");
        return EXIT_FAILURE;
    }

    bytes_read = read(fd, buffer, sizeof(buffer) - 1);

    if (bytes_read < 0)
    {
        perror("read");
        return EXIT_FAILURE;
    }

    buffer[bytes_read] = '\0';

    printf("[PASS] Read %zd bytes: %s", bytes_read, buffer);

    /*
     * TEST 3: NON-BLOCKING READ
     */

    printf("\n[3] NON-BLOCKING READ\n");

    clear_device(fd);

    test_fd = open(DEVICE_PATH, O_RDONLY | O_NONBLOCK);

    if (test_fd < 0)
    {
        perror("open O_NONBLOCK");
        return EXIT_FAILURE;
    }

    bytes_read = read(test_fd, buffer, sizeof(buffer));

    if (bytes_read < 0 && errno == EAGAIN)
    {
        printf("[PASS] Non-blocking read returned EAGAIN.\n");
    }
    else
    {
        printf("[FAIL] Expected EAGAIN, got %zd (errno=%d).\n",
               bytes_read, errno);

        close(test_fd);
        return EXIT_FAILURE;
    }

    close(test_fd);

    /*
     * TEST 4: BLOCKING READ
     */

    printf("\n[4] BLOCKING READ\n");

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
    {
        perror("lseek");
        return EXIT_FAILURE;
    }

    pid_t pid = fork();

    if (pid < 0)
    {
        perror("fork");
        return EXIT_FAILURE;
    }

    if (pid == 0)
    {
        int child_fd;

        sleep(1);

        printf("[Child] Opening device...\n");

        child_fd = open(DEVICE_PATH, O_WRONLY);

        if (child_fd < 0)
        {
            perror("[Child] open");
            _exit(EXIT_FAILURE);
        }

        const char child_message[] = "Hello from child!";

        printf("[Child] Writing data...\n");

        if (write(child_fd, child_message,
                  strlen(child_message)) < 0)
        {
            perror("[Child] write");
            close(child_fd);
            _exit(EXIT_FAILURE);
        }

        printf("[Child] Write completed.\n");

        close(child_fd);
        _exit(EXIT_SUCCESS);
    }

    printf("[Parent] Calling blocking read()...\n");

    bytes_read = read(fd, buffer, sizeof(buffer) - 1);

    if (bytes_read < 0)
    {
        perror("[Parent] read");
        return EXIT_FAILURE;
    }

    buffer[bytes_read] = '\0';

    printf("[Parent] read() returned successfully.\n");
    printf("[Parent] Received: %s\n", buffer);

    check_child(pid);

    if (strcmp(buffer, "Hello from child!") == 0)
    {
        printf("[PASS] Blocking read received correct data.\n");
    }
    else
    {
        printf("[FAIL] Incorrect data received.\n");
        return EXIT_FAILURE;
    }

    /*
     * TEST 5: SIGNAL INTERRUPTION
     */

    printf("\n[5] SIGNAL INTERRUPTION\n");

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
    {
        perror("lseek");
        return EXIT_FAILURE;
    }

    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));

    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGALRM, &sa, NULL) < 0)
    {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    signal_received = 0;

    printf("[Parent] Setting alarm for 2 seconds.\n");

    alarm(2);

    printf("[Parent] Calling blocking read()...\n");

    errno = 0;

    bytes_read = read(fd, buffer, sizeof(buffer));

    alarm(0);

    if (bytes_read < 0 && errno == EINTR && signal_received)
    {
        printf("[PASS] Blocking read interrupted by signal.\n");
    }
    else
    {
        printf("[FAIL] Expected EINTR, got %zd (errno=%d).\n",
               bytes_read, errno);

        return EXIT_FAILURE;
    }

    /*
     * TEST 6: CLEAR WHILE READER IS WAITING
     */

    printf("\n[6] CLEAR WHILE READER IS WAITING\n");

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
    {
        perror("lseek");
        return EXIT_FAILURE;
    }

    pid = fork();

    if (pid < 0)
    {
        perror("fork");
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

        clear_device(child_fd);

        printf("[Child] Buffer cleared. Reader should still wait.\n");

        sleep(1);

        const char child_message[] = "Data after CLEAR!";

        printf("[Child] Writing new data...\n");

        if (write(child_fd, child_message,
                  strlen(child_message)) < 0)
        {
            perror("[Child] write");
            close(child_fd);
            _exit(EXIT_FAILURE);
        }

        close(child_fd);

        _exit(EXIT_SUCCESS);
    }

    printf("[Parent] Calling blocking read()...\n");

    bytes_read = read(fd, buffer, sizeof(buffer) - 1);

    if (bytes_read < 0)
    {
        perror("[Parent] read");
        return EXIT_FAILURE;
    }

    buffer[bytes_read] = '\0';

    printf("[Parent] Received: %s\n", buffer);

    check_child(pid);

    if (strcmp(buffer, "Data after CLEAR!") == 0)
    {
        printf("[PASS] Reader continued waiting after CLEAR and received new data.\n");
    }
    else
    {
        printf("[FAIL] Incorrect data received after CLEAR.\n");
        return EXIT_FAILURE;
    }

    /*
     * FINAL CLEANUP
     */

    printf("\n[7] FINAL CLEANUP\n");

    clear_device(fd);

    __u32 default_limit = BUFFER_SIZE;

    set_limit(fd, default_limit);

    close(fd);

    printf("[PASS] Device closed successfully.\n");

    printf("\n========================================\n");
    printf(" ALL BLOCKING READ TESTS COMPLETED\n");
    printf("========================================\n");

    return EXIT_SUCCESS;
}
