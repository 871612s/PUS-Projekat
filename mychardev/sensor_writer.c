#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <errno.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>

#define DEVICE_PATH "/dev/tempsensor"

#define MIN_TEMPERATURE -40.0
#define MAX_TEMPERATURE 125.0

int main(int argc, char *argv[])
{
    int fd;

    double temperature;
    double scaled_temperature;

    char *end_pointer;

    int32_t temperature_millicelsius;

    ssize_t bytes_written;

    if (argc != 2)
    {
        fprintf(stderr, "Usage: %s <temperature_C>\n", argv[0]);
        return 1;
    }

    // CONVERT INPUT

    errno = 0;

    temperature = strtod(argv[1], &end_pointer);

    if (
        end_pointer == argv[1] ||
        *end_pointer != '\0' ||
        errno == ERANGE ||
        !isfinite(temperature)
    )
    {
        fprintf(stderr, "Invalid temperature value\n");
        return 1;
    }

    // TEMPERATURE VALIDATION

    if (
        temperature < MIN_TEMPERATURE ||
        temperature > MAX_TEMPERATURE
    )
    {
        fprintf(stderr, "Temperature out of range\n");
        return 1;
    }

    // CONVERT TO MILLICELSIUS

    scaled_temperature = temperature * 1000.0;

    temperature_millicelsius = (int32_t)(
        scaled_temperature >= 0
            ? scaled_temperature + 0.5
            : scaled_temperature - 0.5
    );

    // OPEN DEVICE

    fd = open(DEVICE_PATH, O_WRONLY);

    if (fd < 0)
    {
        perror("Failed to open device");
        return 1;
    }

    // WRITE TEMPERATURE

    bytes_written = write(
        fd,
        &temperature_millicelsius,
        sizeof(temperature_millicelsius)
    );

    if (bytes_written < 0)
    {
        perror("Failed to write temperature");
        close(fd);
        return 1;
    }

    if (bytes_written != (ssize_t)sizeof(temperature_millicelsius))
    {
        fprintf(stderr, "Invalid number of bytes written");
        close(fd);
        return 1;
    }

    printf(
        "Temperature written: %.3f C (%d mC)\n",
        temperature,
        (int)temperature_millicelsius
    );

    close(fd);

    return 0;
}
