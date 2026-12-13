#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <errno.h>
#include <signal.h>

#include <fcntl.h>
#include <unistd.h>
#include <poll.h>

#define DEVICE_PATH "/dev/tempsensor"
#define POLL_TIMEOUT 1000

static volatile sig_atomic_t running = 1;


static void handle_signal(int signal_number)
{
    (void)signal_number;
    running = 0;
}


int main(void)
{
    int fd;
    int ret;
    int result = 0;

    struct pollfd sensor_fd;
    struct sigaction sa;

    int32_t temperature_millicelsius;

    ssize_t bytes_read;

    unsigned long sample_count = 0;


    /*
     * Install signal handlers.
     * Ctrl+C or SIGTERM stops the monitoring loop.
     */

    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGINT, &sa, NULL) < 0)
    {
        perror("sigaction SIGINT");
        return 1;
    }

    if (sigaction(SIGTERM, &sa, NULL) < 0)
    {
        perror("sigaction SIGTERM");
        return 1;
    }


    /*
     * Open temperature sensor.
     */

    fd = open(DEVICE_PATH, O_RDONLY);

    if (fd < 0)
    {
        perror("Failed to open temperature sensor");
        return 1;
    }


    sensor_fd.fd = fd;
    sensor_fd.events = POLLIN;
    sensor_fd.revents = 0;


    printf("\n========================================\n");
    printf("     CONTINUOUS TEMPERATURE MONITOR\n");
    printf("========================================\n");

    printf("Waiting for new measurements...\n");
    printf("Press Ctrl+C to stop.\n\n");

    fflush(stdout);


    /*
     * Continuously wait for new measurements.
     */

    while (running)
    {
        sensor_fd.revents = 0;

        ret = poll(&sensor_fd, 1, POLL_TIMEOUT);

        if (ret < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            perror("poll failed");
            result = 1;
            break;
        }

        if (ret == 0)
        {
            continue;
        }


        /*
         * Check for device errors.
         */

        if (sensor_fd.revents & (POLLERR | POLLHUP | POLLNVAL))
        {
            fprintf(
                stderr,
                "Poll error: 0x%x\n",
                sensor_fd.revents
            );

            result = 1;
            break;
        }


        /*
         * New measurement is available.
         */

        if (sensor_fd.revents & (POLLIN | POLLRDNORM))
        {
            bytes_read = read(
                fd,
                &temperature_millicelsius,
                sizeof(temperature_millicelsius)
            );

            if (bytes_read < 0)
            {
                if (errno == EINTR && !running)
                {
                    break;
                }

                perror("read failed");
                result = 1;
                break;
            }

            if (bytes_read != sizeof(temperature_millicelsius))
            {
                fprintf(stderr, "Invalid number of bytes read: %zd\n",
                        bytes_read);

                result = 1;
                break;
            }

            sample_count++;

            printf(
                "[Sample #%lu] Temperature: %.3f C (%d mC)\n",
                sample_count,
                (double)temperature_millicelsius / 1000.0,
                temperature_millicelsius
            );

            fflush(stdout);
        }
    }


    /*
     * Cleanup.
     */

    close(fd);

    printf("\nMonitoring stopped.\n");
    printf("Total samples received: %lu\n", sample_count);

    return result;
}
