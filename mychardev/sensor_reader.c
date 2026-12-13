#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include "mychardev_ioctl.h"

#define DEVICE_PATH "/dev/tempsensor"

#define MIN_TEMPERATURE_C (-40.0)
#define MAX_TEMPERATURE_C (125.0)


static int get_temperature_value(
    int fd,
    unsigned long command,
    const char *description,
    __s32 *value
)
{
    if (ioctl(fd, command, value) < 0)
    {
        perror(description);
        return -1;
    }

    printf(
        "%-35s: %8.3f C (%d mC)\n",
        description,
        (double)*value / 1000.0,
        *value
    );

    return 0;
}


static int parse_temperature(
    const char *argument,
    __s32 *temperature_millicelsius
)
{
    char *end;
    double temperature_celsius;
    double temperature_millicelsius_double;

    errno = 0;

    temperature_celsius = strtod(argument, &end);

    if (
        errno != 0 ||
        end == argument ||
        *end != '\0' ||
        !(temperature_celsius >= MIN_TEMPERATURE_C &&
          temperature_celsius <= MAX_TEMPERATURE_C)
    )
    {
        return -1;
    }

    temperature_millicelsius_double = temperature_celsius * 1000.0;

    if (temperature_millicelsius_double >= 0.0)
    {
        *temperature_millicelsius =
            (__s32)(temperature_millicelsius_double + 0.5);
    }
    else
    {
        *temperature_millicelsius =
            (__s32)(temperature_millicelsius_double - 0.5);
    }

    return 0;
}


static void print_usage(const char *program_name)
{
    printf("Usage:\n");
    printf("  %s                         Read all sensor values\n", program_name);
    printf("  %s --set-threshold <C>     Set alarm threshold\n", program_name);
    printf("  %s --reset-stats           Reset recorded min/max statistics\n", program_name);
    printf("  %s --set-threshold <C> --reset-stats\n", program_name);
}


int main(int argc, char *argv[])
{
    int fd;
    int status = 0;

    int set_threshold = 0;
    int reset_stats = 0;

    __s32 new_threshold = 0;

    __s32 temperature_millicelsius;
    __s32 min_temperature;
    __s32 max_temperature;
    __s32 min_recorded_temperature;
    __s32 max_recorded_temperature;
    __s32 threshold;
    __s32 alarm_status;

    __s32 read_temperature;

    ssize_t bytes_read;


    /*
     * Parse command-line arguments.
     */

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--set-threshold") == 0)
        {
            if (i + 1 >= argc)
            {
                print_usage(argv[0]);
                return 1;
            }

            if (parse_temperature(argv[i + 1], &new_threshold) < 0)
            {
                fprintf(stderr, "Invalid threshold. Valid range: -40 to 125 C.\n");
                return 1;
            }

            set_threshold = 1;
            i++;
        }
        else if (strcmp(argv[i], "--reset-stats") == 0)
        {
            reset_stats = 1;
        }
        else
        {
            print_usage(argv[0]);
            return 1;
        }
    }


    /*
     * Open the temperature sensor.
     *
     * O_RDWR is needed because this program also tests
     * SET_THRESHOLD and RESET_STATS.
     */

    fd = open(DEVICE_PATH, O_RDWR);

    if (fd < 0)
    {
        perror("Failed to open temperature sensor");
        return 1;
    }


    printf("\n========================================\n");
    printf("       TEMPERATURE SENSOR TEST\n");
    printf("========================================\n");


    /*
     * SET_THRESHOLD ioctl
     */

    if (set_threshold)
    {
        printf("\n[SET_THRESHOLD]\n");

        if (ioctl(fd, TEMPSENSOR_SET_THRESHOLD, &new_threshold) < 0)
        {
            perror("Failed to set threshold");
            status = 1;
            goto cleanup;
        }

        printf(
            "New alarm threshold: %.3f C\n",
            (double)new_threshold / 1000.0
        );
    }


    /*
     * RESET_STATS ioctl
     */

    if (reset_stats)
    {
        printf("\n[RESET_STATS]\n");

        if (ioctl(fd, TEMPSENSOR_RESET_STATS) < 0)
        {
            perror("Failed to reset statistics");
            status = 1;
            goto cleanup;
        }

        printf("Temperature statistics reset successfully.\n");
    }


    /*
     * GET ioctl commands
     */

    printf("\n[GET OPERATIONS]\n\n");

    if (get_temperature_value(
            fd,
            TEMPSENSOR_GET_TEMPERATURE,
            "Current temperature",
            &temperature_millicelsius
        ) < 0)
    {
        status = 1;
        goto cleanup;
    }

    if (get_temperature_value(
            fd,
            TEMPSENSOR_GET_MIN_TEMPERATURE,
            "Minimum supported temperature",
            &min_temperature
        ) < 0)
    {
        status = 1;
        goto cleanup;
    }

    if (get_temperature_value(
            fd,
            TEMPSENSOR_GET_MAX_TEMPERATURE,
            "Maximum supported temperature",
            &max_temperature
        ) < 0)
    {
        status = 1;
        goto cleanup;
    }

    if (get_temperature_value(
            fd,
            TEMPSENSOR_GET_MIN_RECORDED_TEMPERATURE,
            "Minimum recorded temperature",
            &min_recorded_temperature
        ) < 0)
    {
        status = 1;
        goto cleanup;
    }

    if (get_temperature_value(
            fd,
            TEMPSENSOR_GET_MAX_RECORDED_TEMPERATURE,
            "Maximum recorded temperature",
            &max_recorded_temperature
        ) < 0)
    {
        status = 1;
        goto cleanup;
    }

    if (get_temperature_value(
            fd,
            TEMPSENSOR_GET_THRESHOLD,
            "Alarm threshold",
            &threshold
        ) < 0)
    {
        status = 1;
        goto cleanup;
    }


    /*
     * GET_ALARM_STATUS ioctl
     */

    if (ioctl(fd, TEMPSENSOR_GET_ALARM_STATUS, &alarm_status) < 0)
    {
        perror("Failed to get alarm status");
        status = 1;
        goto cleanup;
    }

    printf(
        "%-35s: %s (%d)\n",
        "Alarm status",
        alarm_status ? "ACTIVE" : "INACTIVE",
        alarm_status
    );


    /*
     * read() operation
     *
     * This is separate from the ioctl GET_TEMPERATURE operation.
     */

    printf("\n[READ OPERATION]\n\n");

    bytes_read = read(fd, &read_temperature, sizeof(read_temperature));

    if (bytes_read < 0)
    {
        perror("Failed to read temperature");
        status = 1;
        goto cleanup;
    }

    if (bytes_read == 0)
    {
        printf("End of file: no temperature data available.\n");
        status = 1;
        goto cleanup;
    }

    if (bytes_read != sizeof(read_temperature))
    {
        fprintf(stderr, "Invalid number of bytes read: %zd\n", bytes_read);
        status = 1;
        goto cleanup;
    }

    printf(
        "Temperature using read(): %.3f C (%d mC)\n",
        (double)read_temperature / 1000.0,
        read_temperature
    );


    /*
     * Compare read() and ioctl() results.
     */

    printf("\n[RESULT COMPARISON]\n");

    if (read_temperature == temperature_millicelsius)
    {
        printf("PASS: read() and GET_TEMPERATURE return the same value.\n");
    }
    else
    {
        printf("FAIL: read() and GET_TEMPERATURE return different values.\n");
        status = 1;
    }


cleanup:

    close(fd);

    printf("\n========================================\n");
    printf("Test result: %s\n", status == 0 ? "SUCCESS" : "FAILED");
    printf("========================================\n");

    return status;
}
