// LINUX
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>

#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>

#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/errno.h>

// MYCHARDEV
#include "mychardev_ioctl.h"

#define DEVICE_NAME "tempsensor"
#define CLASS_NAME  "tempsensor_class"

#define MIN_TEMPERATURE_MILLICELSIUS (-40000)
#define MAX_TEMPERATURE_MILLICELSIUS 125000


// VARIABLES

static dev_t tempsensor_dev;

static struct cdev tempsensor_cdev;

static struct class *tempsensor_class;

static struct device *tempsensor_device;

static __s32 temperature_millicelsius = 25000;

static DEFINE_MUTEX(temperature_mutex);


// FUNCTION PROTOTYPES

static int __init tempsensor_init(void);

static void __exit tempsensor_exit(void);

static int tempsensor_open(
    struct inode *inode,
    struct file *file
);

static int tempsensor_release(
    struct inode *inode,
    struct file *file
);

static ssize_t tempsensor_write(
    struct file *file,
    const char __user *user_buffer,
    size_t count,
    loff_t *offset
);

static ssize_t tempsensor_read(
    struct file *file,
    char __user *user_buffer,
    size_t count,
    loff_t *offset
);

static long tempsensor_ioctl(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);


// FILE OPERATIONS

static const struct file_operations tempsensor_fops =
{
    .owner          = THIS_MODULE,

    .open           = tempsensor_open,
    .release        = tempsensor_release,

    .read           = tempsensor_read,
    .write          = tempsensor_write,

    .llseek         = default_llseek,

    .unlocked_ioctl = tempsensor_ioctl,
};


// OPEN

static int tempsensor_open(
    struct inode *inode,
    struct file *file
)
{
    (void)inode;
    (void)file;

    pr_info("tempsensor: device opened\n");

    return 0;
}


// RELEASE

static int tempsensor_release(
    struct inode *inode,
    struct file *file
)
{
    (void)inode;
    (void)file;

    pr_info("tempsensor: device closed\n");

    return 0;
}


// WRITE

static ssize_t tempsensor_write(
    struct file *file,
    const char __user *user_buffer,
    size_t count,
    loff_t *offset
)
{
    __s32 new_temperature;

    (void)file;

    if (*offset < 0)
    {
        return -EINVAL;
    }

    if (*offset != 0)
    {
        return -EINVAL;
    }

    if (count == 0)
    {
        return 0;
    }

    if (count != sizeof(__s32))
    {
        return -EINVAL;
    }

    if (copy_from_user(
            &new_temperature,
            user_buffer,
            sizeof(new_temperature)
        ))
    {
        return -EFAULT;
    }

    if (
        new_temperature < MIN_TEMPERATURE_MILLICELSIUS ||
        new_temperature > MAX_TEMPERATURE_MILLICELSIUS
    )
    {
        return -ERANGE;
    }

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    temperature_millicelsius = new_temperature;

    mutex_unlock(&temperature_mutex);

    *offset += sizeof(new_temperature);

    pr_info(
        "tempsensor: temperature updated to %d mC\n",
        new_temperature
    );

    return sizeof(new_temperature);
}


// READ

static ssize_t tempsensor_read(
    struct file *file,
    char __user *user_buffer,
    size_t count,
    loff_t *offset
)
{
    __s32 current_temperature;

    (void)file;

    if (*offset < 0)
    {
        return -EINVAL;
    }

    if (count == 0)
    {
        return 0;
    }

    if (*offset >= sizeof(current_temperature))
    {
        return 0;
    }

    if (*offset != 0)
    {
        return -EINVAL;
    }

    if (count < sizeof(current_temperature))
    {
        return -EINVAL;
    }

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    current_temperature = temperature_millicelsius;

    mutex_unlock(&temperature_mutex);

    if (copy_to_user(
            user_buffer,
            &current_temperature,
            sizeof(current_temperature)
        ))
    {
        return -EFAULT;
    }

    *offset += sizeof(current_temperature);

    pr_info(
        "tempsensor: temperature read (%d mC)\n",
        current_temperature
    );

    return sizeof(current_temperature);
}


// IOCTL

static long tempsensor_ioctl(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 current_temperature;

    (void)file;

    switch (cmd)
    {
        case TEMPSENSOR_GET_TEMPERATURE:
        {
            if (arg == 0)
            {
                return -EFAULT;
            }

            if (mutex_lock_interruptible(&temperature_mutex))
            {
                return -ERESTARTSYS;
            }

            current_temperature = temperature_millicelsius;

            mutex_unlock(&temperature_mutex);

            if (copy_to_user(
                    (__s32 __user *)arg,
                    &current_temperature,
                    sizeof(current_temperature)
                ))
            {
                return -EFAULT;
            }

            pr_info(
                "tempsensor: ioctl temperature read (%d mC)\n",
                current_temperature
            );

            break;
        }

        default:
        {
            return -ENOTTY;
        }
    }

    return 0;
}


// INIT

static int __init tempsensor_init(void)
{
    int ret;

    ret = alloc_chrdev_region(
        &tempsensor_dev,
        0,
        1,
        DEVICE_NAME
    );

    if (ret < 0)
    {
        pr_err("tempsensor: failed to allocate device number\n");
        return ret;
    }

    cdev_init(&tempsensor_cdev, &tempsensor_fops);

    tempsensor_cdev.owner = THIS_MODULE;

    ret = cdev_add(&tempsensor_cdev, tempsensor_dev, 1);

    if (ret < 0)
    {
        goto err_unregister;
    }

    tempsensor_class = class_create(CLASS_NAME);

    if (IS_ERR(tempsensor_class))
    {
        ret = PTR_ERR(tempsensor_class);
        goto err_cdev;
    }

    tempsensor_device = device_create(
        tempsensor_class,
        NULL,
        tempsensor_dev,
        NULL,
        DEVICE_NAME
    );

    if (IS_ERR(tempsensor_device))
    {
        ret = PTR_ERR(tempsensor_device);
        goto err_class;
    }

    pr_info(
        "tempsensor: registered (major=%d, minor=%d)\n",
        MAJOR(tempsensor_dev),
        MINOR(tempsensor_dev)
    );

    pr_info(
        "tempsensor: initial temperature = %d mC\n",
        temperature_millicelsius
    );

    return 0;


err_class:

    class_destroy(tempsensor_class);

err_cdev:

    cdev_del(&tempsensor_cdev);

err_unregister:

    unregister_chrdev_region(tempsensor_dev, 1);

    return ret;
}


// EXIT

static void __exit tempsensor_exit(void)
{
    device_destroy(tempsensor_class, tempsensor_dev);

    class_destroy(tempsensor_class);

    cdev_del(&tempsensor_cdev);

    unregister_chrdev_region(tempsensor_dev, 1);

    pr_info("tempsensor: driver unloaded\n");
}


module_init(tempsensor_init);
module_exit(tempsensor_exit);


MODULE_LICENSE("GPL");
MODULE_AUTHOR("Stefan");
MODULE_DESCRIPTION("Temperature Sensor Character Device Driver");
MODULE_VERSION("1.0");
