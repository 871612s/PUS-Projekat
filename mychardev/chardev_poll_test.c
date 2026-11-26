#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>

#include "mychardev_ioctl.h"

#define DEVICE_PATH "/dev/mydevice"

#define BUFFER_SIZE 256

#define SHORT_TIMEOUT_MS 500
#define LONG_TIMEOUT_MS  3000

static int tests_passed = 0;
static int tests_failed = 0;

/* -------------------------------------------------- */
/* TEST FRAMEWORK                                     */
/* -------------------------------------------------- */

static void pass(const char *message)
{
    printf("[PASS] %s\n", message);
    tests_passed++;
}

static void fail(const char *message)
{
    printf("[FAIL] %s\n", message);
    tests_failed++;
}

static void fatal(const char *message)
{
    perror(message);
    exit(EXIT_FAILURE);
}

static void check(int condition, const char *message)
{
    if (condition)
        pass(message);
    else
        fail(message);
}

/* -------------------------------------------------- */
/* POLL                                               */
/* -------------------------------------------------- */

static int wait_poll(int fd, short events, int timeout_ms)
{
    struct pollfd pfd;

    pfd.fd = fd;
    pfd.events = events;
    pfd.revents = 0;

    int ret = poll(&pfd, 1, timeout_ms);

    if (ret < 0)
        return -1;

    if (ret == 0)
        return 0;

    return (pfd.revents & events) ? 1 : -2;
}

/* -------------------------------------------------- */
/* IOCTL HELPERS                                      */
/* -------------------------------------------------- */

static uint32_t get_size(int fd)
{
    uint32_t value = 0;

    if (ioctl(fd, MYDEVICE_GET_SIZE, &value) < 0)
        fatal("MYDEVICE_GET_SIZE");

    return value;
}

static uint32_t get_limit(int fd)
{
    uint32_t value = 0;

    if (ioctl(fd, MYDEVICE_GET_LIMIT, &value) < 0)
        fatal("MYDEVICE_GET_LIMIT");

    return value;
}

static void clear_device(int fd)
{
    if (ioctl(fd, MYDEVICE_CLEAR, 0) < 0)
        fatal("MYDEVICE_CLEAR");
}

/* -------------------------------------------------- */
/* MAIN                                               */
/* -------------------------------------------------- */

int main(void)
{
    int fd;
    int ret;

    char buffer[BUFFER_SIZE + 1];

    const char message[] = "Hello Character Device!";
    const char part1[] = "Hello ";
    const char part2[] = "World!";

    printf("\n");
    printf("========================================\n");
    printf(" CHARACTER DEVICE FULL TEST\n");
    printf("========================================\n\n");

    /* ---------------------------------------------- */
    /* 1. OPEN / RELEASE                              */
    /* ---------------------------------------------- */

    printf("\n--- 1. OPEN / RELEASE ---\n");

    fd = open(DEVICE_PATH, O_RDWR);

    if (fd < 0)
        fatal("open");

    pass("Device opened successfully.");

    /* ---------------------------------------------- */
    /* 2. INITIAL STATE                               */
    /* ---------------------------------------------- */

    printf("\n--- 2. INITIAL STATE ---\n");

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    check(get_size(fd) == 0,
          "Initial buffer size is zero.");

    check(get_limit(fd) == BUFFER_SIZE,
          "Initial buffer limit is BUFFER_SIZE.");

    /* ---------------------------------------------- */
    /* 3. WRITE                                       */
    /* ---------------------------------------------- */

    printf("\n--- 3. WRITE ---\n");

    ret = write(fd, message, strlen(message));

    check(ret == (int)strlen(message),
          "Write successfully stores data.");

    check(get_size(fd) == strlen(message),
          "GET_SIZE returns the correct size.");

    /* ---------------------------------------------- */
    /* 4. READ                                        */
    /* ---------------------------------------------- */

    printf("\n--- 4. READ ---\n");

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    memset(buffer, 0, sizeof(buffer));

    ret = read(fd, buffer, sizeof(buffer));

    check(ret == (int)strlen(message),
          "Read returns the correct number of bytes.");

    check(strcmp(buffer, message) == 0,
          "Read returns the correct data.");

    /* ---------------------------------------------- */
    /* 5. FILE OFFSET                                 */
    /* ---------------------------------------------- */

    printf("\n--- 5. FILE OFFSET ---\n");

    /*
     * VAŽNO:
     * Brišemo prethodni sadržaj kako bi buffer_size
     * počeo od nule.
     */

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    ret = write(fd, part1, strlen(part1));

    check(ret == (int)strlen(part1),
          "First partial write succeeds.");

    ret = write(fd, part2, strlen(part2));

    check(ret == (int)strlen(part2),
          "Second partial write succeeds.");

    check(get_size(fd) == strlen(part1) + strlen(part2),
          "Buffer size reflects the final file offset.");

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    memset(buffer, 0, sizeof(buffer));

    ret = read(fd, buffer, strlen(part1));

    check(ret == (int)strlen(part1),
          "Partial read returns the requested number of bytes.");

    check(memcmp(buffer, part1, strlen(part1)) == 0,
          "First partial read returns correct data.");

    memset(buffer, 0, sizeof(buffer));

    ret = read(fd, buffer, strlen(part2));

    check(ret == (int)strlen(part2),
          "Second partial read succeeds.");

    check(memcmp(buffer, part2, strlen(part2)) == 0,
          "Second partial read returns correct data.");

    /* EOF */

    ret = read(fd, buffer, sizeof(buffer));

    check(ret == 0,
          "Read returns EOF when file offset reaches buffer_size.");

    /* ---------------------------------------------- */
    /* 6. SEEK                                        */
    /* ---------------------------------------------- */

    printf("\n--- 6. SEEK ---\n");

    ret = lseek(fd, 0, SEEK_SET);

    check(ret == 0,
          "lseek resets file offset to zero.");

    ret = lseek(fd, 3, SEEK_SET);

    check(ret == 3,
          "lseek changes file offset.");

    memset(buffer, 0, sizeof(buffer));

    ret = read(fd, buffer, 5);

    check(ret == 5,
          "Read from non-zero offset succeeds.");

    check(memcmp(buffer, "lo Wo", 5) == 0,
          "Read from non-zero offset returns correct data.");

    /* ---------------------------------------------- */
    /* 7. IOCTL GET_SIZE / GET_LIMIT                  */
    /* ---------------------------------------------- */

    printf("\n--- 7. IOCTL GET ---\n");

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    check(get_size(fd) == 0,
          "GET_SIZE returns zero after CLEAR.");

    check(get_limit(fd) == BUFFER_SIZE,
          "GET_LIMIT returns the default limit.");

    /* ---------------------------------------------- */
    /* 8. IOCTL SET_LIMIT                             */
    /* ---------------------------------------------- */

    printf("\n--- 8. IOCTL SET_LIMIT ---\n");

    {
        uint32_t limit = 128;

        ret = ioctl(fd, MYDEVICE_SET_LIMIT, &limit);

        check(ret == 0,
              "SET_LIMIT changes the buffer limit.");

        check(get_limit(fd) == 128,
              "GET_LIMIT confirms the new limit.");
    }

    /* Invalid zero limit */

    {
        uint32_t limit = 0;

        errno = 0;

        ret = ioctl(fd, MYDEVICE_SET_LIMIT, &limit);

        check(ret < 0 && errno == EINVAL,
              "SET_LIMIT rejects zero.");
    }

    /* Limit greater than BUFFER_SIZE */

    {
        uint32_t limit = BUFFER_SIZE + 1;

        errno = 0;

        ret = ioctl(fd, MYDEVICE_SET_LIMIT, &limit);

        check(ret < 0 && errno == EINVAL,
              "SET_LIMIT rejects values greater than BUFFER_SIZE.");
    }

    /* Cannot set limit below current buffer_size */

    {
        const char data[] = "12345678";

        if (lseek(fd, 0, SEEK_SET) < 0)
            fatal("lseek");

        ret = write(fd, data, 8);

        check(ret == 8,
              "Write 8 bytes before testing EBUSY.");

        uint32_t limit = 4;

        errno = 0;

        ret = ioctl(fd, MYDEVICE_SET_LIMIT, &limit);

        check(ret < 0 && errno == EBUSY,
              "SET_LIMIT rejects a limit smaller than buffer_size.");
    }

    /* ---------------------------------------------- */
    /* 9. WRITE LIMIT                                 */
    /* ---------------------------------------------- */

    printf("\n--- 9. WRITE LIMIT ---\n");

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    {
        uint32_t limit = 8;

        if (ioctl(fd, MYDEVICE_SET_LIMIT, &limit) < 0)
            fatal("SET_LIMIT");
    }

    ret = write(fd, "12345678", 8);

    check(ret == 8,
          "Write succeeds up to buffer_limit.");

    check(get_size(fd) == 8,
          "Buffer size equals the configured limit.");

    errno = 0;

    ret = write(fd, "X", 1);

    check(ret < 0 && errno == ENOSPC,
          "Write beyond buffer_limit returns ENOSPC.");

    /* ---------------------------------------------- */
    /* 10. CLEAR                                      */
    /* ---------------------------------------------- */

    printf("\n--- 10. CLEAR ---\n");

    clear_device(fd);

    check(get_size(fd) == 0,
          "CLEAR resets buffer_size.");

    check(get_limit(fd) == 8,
          "CLEAR does not reset buffer_limit.");

    /*
     * CLEAR ne resetuje file offset.
     * Zato ga eksplicitno vraćamo na nulu.
     */

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    ret = read(fd, buffer, sizeof(buffer));

    check(ret == 0,
          "Read returns EOF after CLEAR.");

    ret = write(fd, "ABCDEFGH", 8);

    check(ret == 8,
          "Write succeeds after CLEAR.");

    /* ---------------------------------------------- */
    /* 11. POLL INITIAL STATE                         */
    /* ---------------------------------------------- */

    printf("\n--- 11. POLL INITIAL STATE ---\n");

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    ret = wait_poll(fd, POLLOUT, SHORT_TIMEOUT_MS);

    check(ret == 1,
          "POLLOUT is reported when writing is possible.");

    ret = wait_poll(fd, POLLIN, SHORT_TIMEOUT_MS);

    check(ret == 0,
          "POLLIN is not reported when buffer is empty.");

    /* ---------------------------------------------- */
    /* 12. POLL READ QUEUE                            */
    /* ---------------------------------------------- */

    printf("\n--- 12. POLL READ QUEUE ---\n");

    /*
     * VAŽNO:
     * Prethodni test je postavio buffer_limit na 8.
     * Vraćamo limit na BUFFER_SIZE kako bi child
     * mogao da upiše celu poruku od 26 bajtova.
     */

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    {
        uint32_t limit = BUFFER_SIZE;

        if (ioctl(fd, MYDEVICE_SET_LIMIT, &limit) < 0)
            fatal("SET_LIMIT");
    }

    {
        pid_t pid;
        int status;

        const char child_message[] = "Hello from child process!\n";

        pid = fork();

        if (pid < 0)
            fatal("fork");

        if (pid == 0)
        {
            int child_fd;

            sleep(1);

            child_fd = open(DEVICE_PATH, O_WRONLY);

            if (child_fd < 0)
                _exit(1);

            ret = write(child_fd,
                        child_message,
                        strlen(child_message));

            close(child_fd);

            _exit(ret == (int)strlen(child_message) ? 0 : 1);
        }

        printf("Parent waiting for POLLIN...\n");

        ret = wait_poll(fd, POLLIN, LONG_TIMEOUT_MS);

        check(ret == 1,
              "Parent wakes up after child write.");

        if (waitpid(pid, &status, 0) < 0)
            fatal("waitpid");

        check(WIFEXITED(status) && WEXITSTATUS(status) == 0,
              "Child process completed its write successfully.");

        memset(buffer, 0, sizeof(buffer));

        ret = read(fd, buffer, sizeof(buffer) - 1);

        check(ret == (int)strlen(child_message),
              "Parent reads data written by child.");

        check(strcmp(buffer, child_message) == 0,
              "Data written by child is correct.");
    }

    ret = wait_poll(fd, POLLIN, SHORT_TIMEOUT_MS);

    check(ret == 0,
          "POLLIN is not reported after reading all available data.");

    /* ---------------------------------------------- */
    /* 13. POLL WRITE QUEUE                           */
    /* ---------------------------------------------- */

    printf("\n--- 13. POLL WRITE QUEUE ---\n");

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    {
        uint32_t limit = 8;

        if (ioctl(fd, MYDEVICE_SET_LIMIT, &limit) < 0)
            fatal("SET_LIMIT");
    }

    ret = write(fd, "12345678", 8);

    check(ret == 8,
          "Buffer reaches its configured limit.");

    ret = wait_poll(fd, POLLOUT, SHORT_TIMEOUT_MS);

    check(ret == 0,
          "POLLOUT is not reported when file offset reaches buffer_limit.");

    /*
     * Child povećava limit sa 8 na 16.
     * Parent čeka na write_queue.
     */

    {
        pid_t pid;
        int status;

        pid = fork();

        if (pid < 0)
            fatal("fork");

        if (pid == 0)
        {
            int child_fd;
            uint32_t new_limit = 16;

            sleep(1);

            child_fd = open(DEVICE_PATH, O_RDWR);

            if (child_fd < 0)
                _exit(1);

            ret = ioctl(child_fd,
                        MYDEVICE_SET_LIMIT,
                        &new_limit);

            close(child_fd);

            _exit(ret == 0 ? 0 : 1);
        }

        printf("Parent waiting for POLLOUT...\n");

        ret = wait_poll(fd, POLLOUT, LONG_TIMEOUT_MS);

        check(ret == 1,
              "Parent wakes up after SET_LIMIT.");

        if (waitpid(pid, &status, 0) < 0)
            fatal("waitpid");

        check(WIFEXITED(status) && WEXITSTATUS(status) == 0,
              "Child successfully increased buffer_limit.");

        check(get_limit(fd) == 16,
              "GET_LIMIT confirms the new limit.");

        ret = write(fd, "ABCDEFGH", 8);

        check(ret == 8,
              "Write succeeds after buffer_limit increases.");

        check(get_size(fd) == 16,
              "Buffer size is updated after the second write.");
    }

    /* ---------------------------------------------- */
    /* 14. POLLIN AFTER LSEEK                          */
    /* ---------------------------------------------- */

    printf("\n--- 14. POLLIN AFTER LSEEK ---\n");

    ret = wait_poll(fd, POLLIN, SHORT_TIMEOUT_MS);

    check(ret == 0,
          "POLLIN is not reported at end of buffer.");

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    ret = wait_poll(fd, POLLIN, SHORT_TIMEOUT_MS);

    check(ret == 1,
          "POLLIN is reported after lseek to the beginning.");

    /* ---------------------------------------------- */
    /* 15. FINAL CLEANUP                              */
    /* ---------------------------------------------- */

    printf("\n--- 15. FINAL CLEANUP ---\n");

    clear_device(fd);

    if (lseek(fd, 0, SEEK_SET) < 0)
        fatal("lseek");

    {
        uint32_t limit = BUFFER_SIZE;

        if (ioctl(fd, MYDEVICE_SET_LIMIT, &limit) < 0)
            fatal("SET_LIMIT");
    }

    check(get_size(fd) == 0,
          "Final buffer size is zero.");

    check(get_limit(fd) == BUFFER_SIZE,
          "Final buffer limit restored to BUFFER_SIZE.");

    if (close(fd) < 0)
        fatal("close");

    pass("Device closed successfully.");

    /* ---------------------------------------------- */
    /* SUMMARY                                        */
    /* ---------------------------------------------- */

    printf("\n");
    printf("========================================\n");
    printf(" TEST SUMMARY\n");
    printf("========================================\n");

    printf("Passed: %d\n", tests_passed);
    printf("Failed: %d\n", tests_failed);

    if (tests_failed == 0)
    {
        printf("\nALL TESTS PASSED!\n");
        return EXIT_SUCCESS;
    }

    printf("\nSOME TESTS FAILED!\n");

    return EXIT_FAILURE;
}