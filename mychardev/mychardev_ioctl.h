#ifndef MYCHARDEV_IOCTL_H
#define MYCHARDEV_IOCTL_H

#include <linux/types.h>
#include <linux/ioctl.h>

#define MYDEVICE_CLEAR          _IO('M', 1)

#define MYDEVICE_GET_SIZE       _IOR('M', 2, __u32)

#define MYDEVICE_GET_LIMIT      _IOR('M', 3, __u32)
#define MYDEVICE_SET_LIMIT      _IOW('M', 4, __u32)

#endif