#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <limits.h>
#include <errno.h>

#include <fcntl.h>
#include <unistd.h>

#define DEVICE_PATH "/dev/tempsensor"

int main(int argc, char *argv[])
{
    int fd;
    int32_t temperature;
    char *end;
    long long value;
    ssize_t ret;

    if (argc != 2)
    {
        fprintf(stderr, "Usage: %s <temperature_mC>\n", argv[0]);
        return 1;
    }

    errno = 0;
    value = strtoll(argv[1], &end, 10);

    if (errno != 0 || end == argv[1] || *end != '\0' ||
        value < INT32_MIN || value > INT32_MAX)
    {
        fprintf(stderr, "Invalid integer value\n");
        return 1;
    }

    temperature = (int32_t)value;

    fd = open(DEVICE_PATH, O_WRONLY);

    if (fd < 0)
    {
        perror("open");
        return 1;
    }

    ret = write(fd, &temperature, sizeof(temperature));

    if (ret < 0)
    {
        perror("write");
        close(fd);
        return 1;
    }

    printf("Kernel accepted temperature: %d mC\n", temperature);

    close(fd);
    return 0;
}
