#ifndef MYCHARDEV_IOCTL_H
#define MYCHARDEV_IOCTL_H

#include <linux/types.h>
#include <linux/ioctl.h>

#define TEMPSENSOR_GET_TEMPERATURE _IOR('T', 1, __s32)

#endif