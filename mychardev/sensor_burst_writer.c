#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>

#include <fcntl.h>
#include <unistd.h>

#define DEVICE_PATH "/dev/tempsensor"

#define FIRST_TEMPERATURE 20000
#define MAX_WRITES 100000

int main(int argc, char *argv[])
{
    int fd;
    char *end;

    unsigned long count;
    unsigned long i;

    int32_t temperature;
    int32_t last_temperature = 0;

    ssize_t bytes_written;

    if (argc != 2)
    {
        fprintf(stderr, "Usage: %s <number_of_writes>\n", argv[0]);
        return 1;
    }

    errno = 0;

    count = strtoul(argv[1], &end, 10);

    if (
        errno != 0 ||
        end == argv[1] ||
        *end != '\0' ||
        argv[1][0] == '-' ||
        count == 0 ||
        count > MAX_WRITES
    )
    {
        fprintf(stderr, "Invalid count. Use a value between 1 and %d.\n",
                MAX_WRITES);
        return 1;
    }

    fd = open(DEVICE_PATH, O_WRONLY);

    if (fd < 0)
    {
        perror("Failed to open temperature sensor");
        return 1;
    }

    for (i = 0; i < count; i++)
    {
        /*
         * Generate different temperatures:
         * 20000 mC, 20001 mC, 20002 mC, ...
         */
        temperature = FIRST_TEMPERATURE + (int32_t)i;
        last_temperature = temperature;

        /*
         * tempsensor_write() requires offset == 0
         * for every write, so reset the file offset.
         */
        if (lseek(fd, 0, SEEK_SET) < 0)
        {
            perror("lseek");
            close(fd);
            return 1;
        }

        bytes_written = write(
            fd,
            &temperature,
            sizeof(temperature)
        );

        if (bytes_written < 0)
        {
            perror("write");
            close(fd);
            return 1;
        }

        if (bytes_written != sizeof(temperature))
        {
            fprintf(stderr, "Incomplete write at measurement %lu\n", i + 1);
            close(fd);
            return 1;
        }
    }

    close(fd);

    printf("\n========================================\n");
    printf(" BURST WRITER FINISHED\n");
    printf("========================================\n");

    printf("Measurements written: %lu\n", count);

    printf(
        "First temperature: %.3f C\n",
        (double)FIRST_TEMPERATURE / 1000.0
    );

    printf(
        "Last temperature:  %.3f C (%d mC)\n",
        (double)last_temperature / 1000.0,
        last_temperature
    );

    return 0;
}
