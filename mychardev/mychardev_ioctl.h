    #ifndef TEMPSENSOR_IOCTL_H
    #define TEMPSENSOR_IOCTL_H

    #include <linux/types.h>
    #include <linux/ioctl.h>

    struct tempsensor_range
    {
        __s32 min_temperature;
        __s32 max_temperature;
    };

    #define TEMPSENSOR_MAGIC_READ  'R'
    #define TEMPSENSOR_MAGIC_IO    'T'
    #define TEMPSENSOR_MAGIC_WRITE 'W'

    #define TEMPSENSOR_GET_TEMPERATURE                  _IOR(TEMPSENSOR_MAGIC_READ, 1, __s32)
    #define TEMPSENSOR_GET_MIN_TEMPERATURE              _IOR(TEMPSENSOR_MAGIC_READ, 2, __s32)
    #define TEMPSENSOR_GET_MAX_TEMPERATURE              _IOR(TEMPSENSOR_MAGIC_READ, 3, __s32)
    #define TEMPSENSOR_GET_MIN_RECORDED_TEMPERATURE     _IOR(TEMPSENSOR_MAGIC_READ, 4, __s32)
    #define TEMPSENSOR_GET_MAX_RECORDED_TEMPERATURE     _IOR(TEMPSENSOR_MAGIC_READ, 5, __s32)
    #define TEMPSENSOR_GET_THRESHOLD                    _IOR(TEMPSENSOR_MAGIC_READ, 6, __s32)
    #define TEMPSENSOR_GET_ALARM_STATUS                 _IOR(TEMPSENSOR_MAGIC_READ, 7, __s32)
    #define TEMPSENSOR_GET_MEASUREMENT_COUNT            _IOR(TEMPSENSOR_MAGIC_READ, 8, __u64)

    #define TEMPSENSOR_RESET_STATS                      _IO(TEMPSENSOR_MAGIC_IO, 1)

    #define TEMPSENSOR_SET_THRESHOLD                    _IOW(TEMPSENSOR_MAGIC_WRITE, 1, __s32)
    #define TEMPSENSOR_SET_RANGE                        _IOW(TEMPSENSOR_MAGIC_WRITE, 2, struct tempsensor_range)

    #endif