#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <errno.h>

#include <fcntl.h>
#include <unistd.h>
#include <poll.h>

#define DEVICE_PATH "/dev/tempsensor"
#define POLL_TIMEOUT 15000

int main(void)
{
    int fd;
    int ret;

    struct pollfd sensor_fd;

    int32_t temperature_millicelsius;

    ssize_t bytes_read;

    fd = open(DEVICE_PATH, O_RDONLY);

    if (fd < 0)
    {
        perror("Failed to open temperature sensor");
        return 1;
    }

    sensor_fd.fd = fd;
    sensor_fd.events = POLLIN;
    sensor_fd.revents = 0;

    printf("Waiting for a new temperature measurement...\n");
    fflush(stdout);

    ret = poll(&sensor_fd, 1, POLL_TIMEOUT);

    if (ret < 0)
    {
        perror("poll failed");
        close(fd);
        return 1;
    }

    if (ret == 0)
    {
        printf("Timeout: no new measurement received.\n");
        close(fd);
        return 1;
    }

    if (sensor_fd.revents & (POLLERR | POLLHUP | POLLNVAL))
    {
        printf("Poll reported an error: 0x%x\n", sensor_fd.revents);
        close(fd);
        return 1;
    }

    if (sensor_fd.revents & (POLLIN | POLLRDNORM))
    {
        printf("New measurement is available!\n");

        bytes_read = read(
            fd,
            &temperature_millicelsius,
            sizeof(temperature_millicelsius)
        );

        if (bytes_read < 0)
        {
            perror("read failed");
            close(fd);
            return 1;
        }

        if (bytes_read != sizeof(temperature_millicelsius))
        {
            fprintf(stderr, "Invalid number of bytes read.\n");
            close(fd);
            return 1;
        }

        printf(
            "Temperature: %.3f C (%d mC)\n",
            (double)temperature_millicelsius / 1000.0,
            temperature_millicelsius
        );
    }

    close(fd);

    return 0;
}
