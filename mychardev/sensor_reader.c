#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>

#define DEVICE_PATH "/dev/tempsensor"

int main(void)
{
    int fd;
    int32_t temperature_millicelsius;
    ssize_t bytes_read;

    fd = open(DEVICE_PATH, O_RDONLY);

    if (fd < 0)
    {
        perror("Failed to open device");
        return 1;
    }

    bytes_read = read(
        fd,
        &temperature_millicelsius,
        sizeof(temperature_millicelsius)
    );

    if (bytes_read < 0)
    {
        perror("Failed to read temperature");
        close(fd);
        return 1;
    }

    if (bytes_read != sizeof(temperature_millicelsius))
    {
        fprintf(stderr, "Invalid temperature data size\n");
        close(fd);
        return 1;
    }

    printf(
        "Temperature: %.3f C\n",
        (double)temperature_millicelsius / 1000.0
    );

    close(fd);

    return 0;
}
