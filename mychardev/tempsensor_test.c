// LINUX
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include <fcntl.h>
#include <unistd.h>

#include <sys/ioctl.h>
#include <sys/types.h>

#include <poll.h>
#include <errno.h>

// MYCHARDEV
#include "mychardev_ioctl.h"

// CONFIGURATION

#define DEVICE_PATH             "/dev/tempsensor"

#define MIN_TEMPERATURE         (-150000)
#define MAX_TEMPERATURE         150000

#define DEFAULT_MIN_TEMPERATURE (-30000)
#define DEFAULT_MAX_TEMPERATURE 120000

#define DEFAULT_THRESHOLD       50000

#define POLL_TIMEOUT_MS         10000

#define UNKNOWN_IOCTL           _IO('X', 0x7f)

#define INVALID_POINTER         ((void *)(uintptr_t)1)


// HELPER FUNCTIONS

static void fail(const char *message)
{
    fprintf(stderr, "\n[FAIL] %s\n", message);
    exit(EXIT_FAILURE);
}


static int open_device(int flags)
{
    int fd;

    fd = open(DEVICE_PATH, flags);

    if (fd < 0)
    {
        perror("open " DEVICE_PATH);
        exit(EXIT_FAILURE);
    }

    return fd;
}


static void expect_i32(
    const char *description,
    int32_t actual,
    int32_t expected
)
{
    if (actual != expected)
    {
        fprintf(
            stderr,
            "[FAIL] %s: expected %d, got %d.\n",
            description,
            expected,
            actual
        );

        exit(EXIT_FAILURE);
    }

    printf(
        "[PASS] %s = %d\n",
        description,
        actual
    );
}


static void expect_ioctl_errno(
    int fd,
    unsigned long request,
    void *argument,
    int expected_errno,
    const char *description
)
{
    int result;
    int saved_errno;

    errno = 0;

    result = ioctl(
        fd,
        request,
        argument
    );

    saved_errno = errno;

    if (
        result != -1 ||
        saved_errno != expected_errno
    )
    {
        fprintf(
            stderr,
            "[FAIL] %s: expected errno=%d (%s), "
            "got result=%d, errno=%d (%s).\n",
            description,
            expected_errno,
            strerror(expected_errno),
            result,
            saved_errno,
            saved_errno ? strerror(saved_errno) : "no error"
        );

        exit(EXIT_FAILURE);
    }

    printf(
        "[PASS] %s returned %s.\n",
        description,
        strerror(expected_errno)
    );
}


static void expect_read_errno(
    int fd,
    void *buffer,
    size_t count,
    int expected_errno,
    const char *description
)
{
    ssize_t result;
    int saved_errno;

    errno = 0;

    result = read(fd, buffer, count);

    saved_errno = errno;

    if (
        result != -1 ||
        saved_errno != expected_errno
    )
    {
        fprintf(
            stderr,
            "[FAIL] %s: expected errno=%d (%s), "
            "got result=%zd, errno=%d (%s).\n",
            description,
            expected_errno,
            strerror(expected_errno),
            result,
            saved_errno,
            saved_errno ? strerror(saved_errno) : "no error"
        );

        exit(EXIT_FAILURE);
    }

    printf(
        "[PASS] %s returned %s.\n",
        description,
        strerror(expected_errno)
    );
}


static int32_t ioctl_get_i32(
    int fd,
    unsigned long request,
    const char *description
)
{
    int32_t value = 0;

    if (ioctl(fd, request, &value) < 0)
    {
        perror(description);
        exit(EXIT_FAILURE);
    }

    return value;
}

static uint64_t ioctl_get_measurement_count(int fd)
{
    uint64_t count = 0;

    if (ioctl(fd, TEMPSENSOR_GET_MEASUREMENT_COUNT, &count) < 0)
    {
        perror("TEMPSENSOR_GET_MEASUREMENT_COUNT");
        exit(EXIT_FAILURE);
    }

    return count;
}


static void ioctl_set_threshold(
    int fd,
    int32_t threshold
)
{
    if (
        ioctl(
            fd,
            TEMPSENSOR_SET_THRESHOLD,
            &threshold
        ) < 0
    )
    {
        perror("TEMPSENSOR_SET_THRESHOLD");
        exit(EXIT_FAILURE);
    }
}


static void ioctl_set_range(
    int fd,
    int32_t min_temperature,
    int32_t max_temperature
)
{
    struct tempsensor_range range;

    range.min_temperature = min_temperature;
    range.max_temperature = max_temperature;

    if (ioctl(fd, TEMPSENSOR_SET_RANGE, &range) < 0)
    {
        perror("TEMPSENSOR_SET_RANGE");
        exit(EXIT_FAILURE);
    }
}


static void expect_sensor_range(
    int fd,
    int32_t expected_min,
    int32_t expected_max,
    const char *description
)
{
    int32_t actual_min;
    int32_t actual_max;

    actual_min = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_MIN_TEMPERATURE,
        "TEMPSENSOR_GET_MIN_TEMPERATURE"
    );

    actual_max = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_MAX_TEMPERATURE,
        "TEMPSENSOR_GET_MAX_TEMPERATURE"
    );

    expect_i32(description, actual_min, expected_min);
    expect_i32("Configured maximum temperature", actual_max, expected_max);
}


static int32_t read_temperature(int fd)
{
    int32_t temperature;
    ssize_t bytes_read;

    bytes_read = read(
        fd,
        &temperature,
        sizeof(temperature)
    );

    if (bytes_read < 0)
    {
        perror("read temperature");
        exit(EXIT_FAILURE);
    }

    if (bytes_read != sizeof(temperature))
    {
        fail("read() returned an unexpected number of bytes.");
    }

    return temperature;
}


static int32_t ioctl_get_temperature(int fd)
{
    return ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_TEMPERATURE,
        "TEMPSENSOR_GET_TEMPERATURE"
    );
}


static int32_t ioctl_get_alarm_status(int fd)
{
    return ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_ALARM_STATUS,
        "TEMPSENSOR_GET_ALARM_STATUS"
    );
}


// TEST 1: READ INTERFACE

static void test_read_interface(int fd)
{
    int32_t ioctl_temperature;
    int32_t read_temperature_value;
    int32_t second_read_value;

    ssize_t result;

    printf("\n========================================\n");
    printf("[1] READ INTERFACE\n");
    printf("========================================\n");

    // Get temperature using IOCTL.
    ioctl_temperature = ioctl_get_temperature(fd);

    printf(
        "[INFO] IOCTL temperature: %d mC\n",
        ioctl_temperature
    );

    // Read zero bytes.
    result = read(fd, NULL, 0);

    if (result != 0)
    {
        fail("Zero-length read should return 0.");
    }

    printf("[PASS] Zero-length read returned 0.\n");

    // Read with an insufficient buffer.
    expect_read_errno(
        fd,
        &read_temperature_value,
        sizeof(read_temperature_value) - 1,
        EINVAL,
        "Read with insufficient buffer size"
    );

    // Read with an invalid userspace pointer.
    expect_read_errno(
        fd,
        INVALID_POINTER,
        sizeof(read_temperature_value),
        EFAULT,
        "Read with invalid userspace pointer"
    );

    // Read actual temperature.
    read_temperature_value = read_temperature(fd);

    expect_i32(
        "read() temperature",
        read_temperature_value,
        ioctl_temperature
    );

    // Read again.
    second_read_value = read_temperature(fd);

    expect_i32(
        "Repeated read() temperature",
        second_read_value,
        read_temperature_value
    );

    printf(
        "[PASS] read() returned a 32-bit temperature snapshot.\n"
    );
}


// TEST 2: GET IOCTL COMMANDS

static void test_get_ioctls(int fd)
{
    int32_t current_temperature;

    int32_t min_temperature;
    int32_t max_temperature;

    int32_t min_recorded;
    int32_t max_recorded;

    int32_t threshold;
    int32_t alarm;

    printf("\n========================================\n");
    printf("[2] GET IOCTL COMMANDS\n");
    printf("========================================\n");

    current_temperature = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_TEMPERATURE,
        "TEMPSENSOR_GET_TEMPERATURE"
    );

    min_temperature = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_MIN_TEMPERATURE,
        "TEMPSENSOR_GET_MIN_TEMPERATURE"
    );

    max_temperature = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_MAX_TEMPERATURE,
        "TEMPSENSOR_GET_MAX_TEMPERATURE"
    );

    min_recorded = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_MIN_RECORDED_TEMPERATURE,
        "TEMPSENSOR_GET_MIN_RECORDED_TEMPERATURE"
    );

    max_recorded = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_MAX_RECORDED_TEMPERATURE,
        "TEMPSENSOR_GET_MAX_RECORDED_TEMPERATURE"
    );

    threshold = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_THRESHOLD,
        "TEMPSENSOR_GET_THRESHOLD"
    );

    alarm = ioctl_get_alarm_status(fd);

    printf("\n[INFO] SENSOR STATE\n");

    printf(
        "Current temperature: %d mC (%.3f C)\n",
        current_temperature,
        current_temperature / 1000.0
    );

    printf(
        "Minimum limit:      %d mC\n",
        min_temperature
    );

    printf(
        "Maximum limit:      %d mC\n",
        max_temperature
    );

    printf(
        "Minimum recorded:   %d mC\n",
        min_recorded
    );

    printf(
        "Maximum recorded:   %d mC\n",
        max_recorded
    );

    printf(
        "Alarm threshold:    %d mC\n",
        threshold
    );

    printf(
        "Alarm status:       %s\n",
        alarm ? "ACTIVE" : "INACTIVE"
    );

    // Verify sensor limits.
    expect_i32(
        "Initial minimum temperature limit",
        min_temperature,
        DEFAULT_MIN_TEMPERATURE
    );

    expect_i32(
        "Initial maximum temperature limit",
        max_temperature,
        DEFAULT_MAX_TEMPERATURE
    );

    // Verify current temperature is within sensor limits.
    if (
        current_temperature < DEFAULT_MIN_TEMPERATURE ||
        current_temperature > DEFAULT_MAX_TEMPERATURE
    )
    {
        fail("Current temperature is outside sensor limits.");
    }

    printf("[PASS] Current temperature is within sensor limits.\n");

    // Verify recorded statistics.
    if (min_recorded > max_recorded)
    {
        fail("Minimum recorded temperature exceeds maximum.");
    }

    if (
        current_temperature < min_recorded ||
        current_temperature > max_recorded
    )
    {
        fail("Current temperature is outside recorded statistics.");
    }

    printf("[PASS] Recorded minimum and maximum are consistent.\n");

    // Verify alarm state.
    expect_i32(
        "Alarm status",
        alarm,
        current_temperature >= threshold
    );
}


// TEST 3: CONFIGURABLE SENSOR RANGE

static void test_set_range(int fd)
{
    struct tempsensor_range invalid_range;

    printf("\n========================================\n");
    printf("[3] CONFIGURABLE SENSOR RANGE\n");
    printf("========================================\n");

    // Lower edge of the allowed interval: -150 C to 0 C.
    ioctl_set_range(fd, -150000, 0);
    expect_sensor_range(fd, -150000, 0, "Range minimum (-150 C)");

    // Upper edge of the allowed interval: 0 C to 150 C.
    ioctl_set_range(fd, 0, 150000);
    expect_sensor_range(fd, 0, 150000, "Range maximum (150 C)");

    // User's requested initial/default range: -30 C to 120 C.
    ioctl_set_range(fd, DEFAULT_MIN_TEMPERATURE, DEFAULT_MAX_TEMPERATURE);
    expect_sensor_range(
        fd,
        DEFAULT_MIN_TEMPERATURE,
        DEFAULT_MAX_TEMPERATURE,
        "Restored default range (-30 C to 120 C)"
    );

    // Invalid span: 130 C instead of exactly 150 C.
    invalid_range.min_temperature = -30000;
    invalid_range.max_temperature = 100000;

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_SET_RANGE,
        &invalid_range,
        ERANGE,
        "SET_RANGE with span other than 150 C"
    );

    // Correct span, but minimum is below -150 C.
    invalid_range.min_temperature = -160000;
    invalid_range.max_temperature = -10000;

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_SET_RANGE,
        &invalid_range,
        ERANGE,
        "SET_RANGE below allowed minimum"
    );

    // Correct span, but maximum is above +150 C.
    invalid_range.min_temperature = 10000;
    invalid_range.max_temperature = 160000;

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_SET_RANGE,
        &invalid_range,
        ERANGE,
        "SET_RANGE above allowed maximum"
    );

    // Invalid requests must not modify the currently configured range.
    expect_sensor_range(
        fd,
        DEFAULT_MIN_TEMPERATURE,
        DEFAULT_MAX_TEMPERATURE,
        "Range after rejected requests"
    );

    printf("[PASS] Configurable sensor range tests completed.\n");
}


// TEST 4: SET_THRESHOLD

static void test_set_threshold(int fd)
{
    int32_t current_temperature;
    int32_t original_threshold;

    int32_t new_threshold;
    int32_t alarm;

    printf("\n========================================\n");
    printf("[3] SET_THRESHOLD\n");
    printf("========================================\n");

    current_temperature = ioctl_get_temperature(fd);

    original_threshold = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_THRESHOLD,
        "TEMPSENSOR_GET_THRESHOLD"
    );

    printf(
        "[INFO] Current temperature: %d mC\n",
        current_temperature
    );

    printf(
        "[INFO] Original threshold: %d mC\n",
        original_threshold
    );

    // Set minimum threshold.
    new_threshold = MIN_TEMPERATURE;

    ioctl_set_threshold(fd, new_threshold);

    printf(
        "[INFO] Threshold changed to %d mC\n",
        new_threshold
    );

    alarm = ioctl_get_alarm_status(fd);

    expect_i32(
        "Alarm with minimum threshold",
        alarm,
        1
    );

    // Set maximum threshold.
    new_threshold = MAX_TEMPERATURE;

    ioctl_set_threshold(fd, new_threshold);

    printf(
        "[INFO] Threshold changed to %d mC\n",
        new_threshold
    );

    alarm = ioctl_get_alarm_status(fd);

    expect_i32(
        "Alarm with maximum threshold",
        alarm,
        current_temperature >= MAX_TEMPERATURE
    );

    // Restore original threshold.
    ioctl_set_threshold(
        fd,
        original_threshold
    );

    alarm = ioctl_get_alarm_status(fd);

    expect_i32(
        "Alarm after restoring original threshold",
        alarm,
        current_temperature >= original_threshold
    );

    // Invalid threshold below minimum.
    new_threshold = MIN_TEMPERATURE - 1;

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_SET_THRESHOLD,
        &new_threshold,
        ERANGE,
        "SET_THRESHOLD below minimum"
    );

    // Invalid threshold above maximum.
    new_threshold = MAX_TEMPERATURE + 1;

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_SET_THRESHOLD,
        &new_threshold,
        ERANGE,
        "SET_THRESHOLD above maximum"
    );

    // Verify threshold was not changed by invalid requests.
    expect_i32(
        "Threshold after invalid requests",
        ioctl_get_i32(
            fd,
            TEMPSENSOR_GET_THRESHOLD,
            "TEMPSENSOR_GET_THRESHOLD"
        ),
        original_threshold
    );

    printf("[PASS] SET_THRESHOLD boundary tests completed.\n");
}


// TEST 5: INVALID IOCTL REQUESTS

static void test_invalid_ioctls(int fd)
{
    printf("\n========================================\n");
    printf("[5] INVALID IOCTL REQUESTS\n");
    printf("========================================\n");

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_GET_TEMPERATURE,
        NULL,
        EFAULT,
        "GET_TEMPERATURE with NULL pointer"
    );

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_GET_TEMPERATURE,
        INVALID_POINTER,
        EFAULT,
        "GET_TEMPERATURE with invalid pointer"
    );

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_SET_THRESHOLD,
        NULL,
        EFAULT,
        "SET_THRESHOLD with NULL pointer"
    );

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_SET_THRESHOLD,
        INVALID_POINTER,
        EFAULT,
        "SET_THRESHOLD with invalid pointer"
    );

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_SET_RANGE,
        NULL,
        EFAULT,
        "SET_RANGE with NULL pointer"
    );

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_SET_RANGE,
        INVALID_POINTER,
        EFAULT,
        "SET_RANGE with invalid pointer"
    );

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_GET_MEASUREMENT_COUNT,
        NULL,
        EFAULT,
        "GET_MEASUREMENT_COUNT with NULL pointer"
    );

    expect_ioctl_errno(
        fd,
        TEMPSENSOR_GET_MEASUREMENT_COUNT,
        INVALID_POINTER,
        EFAULT,
        "GET_MEASUREMENT_COUNT with invalid pointer"
    );

    expect_ioctl_errno(
        fd,
        UNKNOWN_IOCTL,
        NULL,
        ENOTTY,
        "Unknown IOCTL command"
    );
}


// TEST 6: RESET_STATS

static void test_reset_stats(int fd)
{
    int32_t current_temperature;
    int32_t min_recorded;
    int32_t max_recorded;

    uint64_t count_before_reset;
    uint64_t count_after_reset;
    uint64_t count_after_wait;

    printf("\n========================================\n");
    printf("[6] RESET_STATS AND MEASUREMENT COUNT\n");
    printf("========================================\n");

    current_temperature = ioctl_get_temperature(fd);
    count_before_reset = ioctl_get_measurement_count(fd);

    printf(
        "[INFO] Temperature before reset: %d mC\n",
        current_temperature
    );
    printf(
        "[INFO] Measurement count before reset: %llu\n",
        (unsigned long long)count_before_reset
    );

    // Reset driver statistics, including its measurement counter.
    if (ioctl(fd, TEMPSENSOR_RESET_STATS) < 0)
    {
        perror("TEMPSENSOR_RESET_STATS");
        exit(EXIT_FAILURE);
    }

    printf("[PASS] RESET_STATS returned successfully.\n");

    // The worker runs periodically, so it may record another sample
    // between RESET_STATS and this GET ioctl. The count must nevertheless
    // be lower than the count accumulated before reset.
    count_after_reset = ioctl_get_measurement_count(fd);

    if (count_after_reset >= count_before_reset)
    {
        fprintf(
            stderr,
            "[FAIL] Measurement count was not reset: before=%llu, after=%llu.\n",
            (unsigned long long)count_before_reset,
            (unsigned long long)count_after_reset
        );
        exit(EXIT_FAILURE);
    }

    printf(
        "[PASS] Measurement count reset: %llu -> %llu\n",
        (unsigned long long)count_before_reset,
        (unsigned long long)count_after_reset
    );

    // Wait while the sensor temperature remains unchanged. The driver
    // should still count every successful periodic shared-memory snapshot.
    sleep(1);

    count_after_wait = ioctl_get_measurement_count(fd);

    if (count_after_wait <= count_after_reset)
    {
        fprintf(
            stderr,
            "[FAIL] Measurement count did not increase while temperature "
            "was unchanged: before wait=%llu, after wait=%llu.\n",
            (unsigned long long)count_after_reset,
            (unsigned long long)count_after_wait
        );
        exit(EXIT_FAILURE);
    }

    printf(
        "[PASS] Driver counted periodic samples without a temperature change: "
        "%llu -> %llu\n",
        (unsigned long long)count_after_reset,
        (unsigned long long)count_after_wait
    );

    // Verify that RESET_STATS also resets recorded min/max to current temp.
    min_recorded = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_MIN_RECORDED_TEMPERATURE,
        "TEMPSENSOR_GET_MIN_RECORDED_TEMPERATURE"
    );

    max_recorded = ioctl_get_i32(
        fd,
        TEMPSENSOR_GET_MAX_RECORDED_TEMPERATURE,
        "TEMPSENSOR_GET_MAX_RECORDED_TEMPERATURE"
    );

    expect_i32(
        "Minimum after reset",
        min_recorded,
        current_temperature
    );

    expect_i32(
        "Maximum after reset",
        max_recorded,
        current_temperature
    );

    printf("[PASS] Statistics and measurement counter tests completed.\n");
}

// TEST 7: WRITE IS NOT SUPPORTED

static void test_write_not_supported(void)
{
    int fd;
    ssize_t result;

    int32_t test_temperature = 25000;

    printf("\n========================================\n");
    printf("[7] WRITE IS NOT SUPPORTED\n");
    printf("========================================\n");

    fd = open_device(O_WRONLY);

    errno = 0;

    result = write(
        fd,
        &test_temperature,
        sizeof(test_temperature)
    );

    if (result != -1 || errno != EINVAL)
    {
        fprintf(
            stderr,
            "[FAIL] write() should return EINVAL. "
            "Result=%zd, errno=%d (%s).\n",
            result,
            errno,
            errno ? strerror(errno) : "no error"
        );

        close(fd);
        exit(EXIT_FAILURE);
    }

    printf(
        "[PASS] write() is not implemented and returned EINVAL.\n"
    );

    close(fd);
}


// TEST 8: POLL

static void test_poll_new_measurement(void)
{
    int fd;

    struct pollfd pfd;

    int poll_result;

    int32_t temperature;

    char input[16];

    printf("\n========================================\n");
    printf("[8] POLL NEW MEASUREMENT\n");
    printf("========================================\n");

    fd = open_device(O_RDONLY | O_NONBLOCK);

    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    // No new measurement should be available immediately after open.
    poll_result = poll(
        &pfd,
        1,
        0
    );

    if (poll_result < 0)
    {
        perror("poll initial state");
        close(fd);
        exit(EXIT_FAILURE);
    }

    if (poll_result != 0)
    {
        fprintf(
            stderr,
            "[FAIL] POLLIN unexpectedly set before a new measurement. "
            "revents=0x%x\n",
            pfd.revents
        );

        close(fd);
        exit(EXIT_FAILURE);
    }

    printf(
        "[PASS] POLLIN is clear when there is no new measurement.\n"
    );

    printf("\n");
    printf("============================================\n");
    printf(" ACTION REQUIRED ON UBUNTU HOST\n");
    printf("============================================\n");

    printf(
        "In another Ubuntu terminal, execute:\n\n"
        "    ./sensor_control.py set 33.25\n\n"
        "After the command succeeds, return here and press ENTER.\n"
    );

    if (fgets(input, sizeof(input), stdin) == NULL)
    {
        close(fd);
        fail("Could not read confirmation from terminal.");
    }

    // Wait for a new measurement.
    pfd.revents = 0;

    poll_result = poll(
        &pfd,
        1,
        POLL_TIMEOUT_MS
    );

    if (poll_result < 0)
    {
        perror("poll new measurement");
        close(fd);
        exit(EXIT_FAILURE);
    }

    if (poll_result == 0)
    {
        close(fd);
        fail("poll() timed out waiting for a new measurement.");
    }

    if (!(pfd.revents & (POLLIN | POLLRDNORM)))
    {
        fprintf(
            stderr,
            "[FAIL] Expected POLLIN, got revents=0x%x\n",
            pfd.revents
        );

        close(fd);
        exit(EXIT_FAILURE);
    }

    printf(
        "[PASS] poll() detected a new measurement.\n"
    );

    // Read the new temperature.
    temperature = read_temperature(fd);

    printf(
        "[INFO] Temperature received through read(): %d mC (%.3f C)\n",
        temperature,
        temperature / 1000.0
    );

    // Reading should consume the current generation for this file.
    pfd.revents = 0;

    poll_result = poll(
        &pfd,
        1,
        0
    );

    if (poll_result < 0)
    {
        perror("poll after read");
        close(fd);
        exit(EXIT_FAILURE);
    }

    if (
        poll_result != 0 &&
        (pfd.revents & (POLLIN | POLLRDNORM))
    )
    {
        close(fd);
        fail("POLLIN remained set after reading the new measurement.");
    }

    printf(
        "[PASS] POLLIN cleared after read().\n"
    );

    close(fd);
}


// MAIN

int main(void)
{
    int fd;

    setvbuf(
        stdout,
        NULL,
        _IONBF,
        0
    );

    printf("\n");
    printf("=============================================\n");
    printf(" TEMPERATURE SENSOR DRIVER TEST\n");
    printf("=============================================\n");

    printf("[INFO] Device: %s\n", DEVICE_PATH);

    fd = open_device(O_RDONLY);

    printf("[PASS] Character device opened successfully.\n");

    test_read_interface(fd);

    test_get_ioctls(fd);

    test_set_range(fd);

    test_set_threshold(fd);

    test_invalid_ioctls(fd);

    test_reset_stats(fd);

    test_write_not_supported();

    if (close(fd) < 0)
    {
        perror("close");
        return EXIT_FAILURE;
    }

    printf("[PASS] Main device descriptor closed.\n");

    test_poll_new_measurement();

    printf("\n");
    printf("=============================================\n");
    printf(" ALL TEMPSENSOR TESTS PASSED\n");
    printf("=============================================\n");

    return EXIT_SUCCESS;
}
