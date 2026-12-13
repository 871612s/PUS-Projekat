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

#include <linux/poll.h>
#include <linux/wait.h>

#include <linux/slab.h>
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

#define START_TEMP 25000

static __s32 temperature_millicelsius = START_TEMP;

static __s32 min_recorded_temperature = START_TEMP;

static __s32 max_recorded_temperature = START_TEMP;
static __s32 alarm_threshold = 50000;

static bool alarm_active = false;

static unsigned long measurement_count = 0;

static DEFINE_MUTEX(temperature_mutex);

static DECLARE_WAIT_QUEUE_HEAD(temperature_wait_queue);

static unsigned long measurement_generation = 0;

// TYPEDEF

typedef long (*tempsensor_ioctl_fn)(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

// STRUCT
struct tempsensor_ioctl_entry
{
    unsigned int cmd;

    tempsensor_ioctl_fn handler;
};

struct tempsensor_file_data
{
    unsigned long last_seen_generation;
};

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

static __poll_t tempsensor_poll(
    struct file *file,
    struct poll_table_struct *wait
);

static long ioctl_get_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

static long ioctl_get_min_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

static long ioctl_get_max_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

static long ioctl_get_min_recorded_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

static long ioctl_get_max_recorded_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

static long ioctl_get_threshold(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

static long ioctl_get_alarm_status(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

static long ioctl_reset_stats(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

static long ioctl_set_threshold(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
);

//IOCTL FUNCTIONS IMPELEMNTATION

static long ioctl_get_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 current_temperature;

    (void)file;
    (void)cmd;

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

    return 0;
}

static long ioctl_get_min_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 min_temperature;

    (void)file;
    (void)cmd;

    if (arg == 0)
    {
        return -EFAULT;
    }

    min_temperature = MIN_TEMPERATURE_MILLICELSIUS;

    if (copy_to_user(
            (__s32 __user *)arg,
            &min_temperature,
            sizeof(min_temperature)
        ))
    {
        return -EFAULT;
    }

    pr_info(
        "tempsensor: ioctl min temperature read (%d mC)\n",
        min_temperature
    );

    return 0;
}

static long ioctl_get_max_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 max_temperature;

    (void)file;
    (void)cmd;

    if (arg == 0)
    {
        return -EFAULT;
    }

    max_temperature = MAX_TEMPERATURE_MILLICELSIUS;

    if (copy_to_user(
            (__s32 __user *)arg,
            &max_temperature,
            sizeof(max_temperature)
        ))
    {
        return -EFAULT;
    }

    pr_info(
        "tempsensor: ioctl max temperature read (%d mC)\n",
        max_temperature
    );

    return 0;
}

static long ioctl_get_min_recorded_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 current_min_recorded_temperature;

    (void)file;
    (void)cmd;

    if (arg == 0)
    {
        return -EFAULT;
    }

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    current_min_recorded_temperature = min_recorded_temperature;

    mutex_unlock(&temperature_mutex);

    if (copy_to_user(
            (__s32 __user *)arg,
            &current_min_recorded_temperature,
            sizeof(current_min_recorded_temperature)
        ))
    {
        return -EFAULT;
    }

    pr_info(
        "tempsensor: ioctl min recorded temperature read (%d mC)\n",
        current_min_recorded_temperature
    );

    return 0;
}

static long ioctl_get_max_recorded_temperature(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 current_max_recorded_temperature;

    (void)file;
    (void)cmd;

    if (arg == 0)
    {
        return -EFAULT;
    }

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    current_max_recorded_temperature = max_recorded_temperature;

    mutex_unlock(&temperature_mutex);

    if (copy_to_user(
            (__s32 __user *)arg,
            &current_max_recorded_temperature,
            sizeof(current_max_recorded_temperature)
        ))
    {
        return -EFAULT;
    }

    pr_info(
        "tempsensor: ioctl max recorded temperature read (%d mC)\n",
        current_max_recorded_temperature
    );

    return 0;
}

static long ioctl_get_threshold(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 current_threshold;

    (void)file;
    (void)cmd;

    if (arg == 0)
    {
        return -EFAULT;
    }

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    current_threshold = alarm_threshold;

    mutex_unlock(&temperature_mutex);

    if (copy_to_user(
            (__s32 __user *)arg,
            &current_threshold,
            sizeof(current_threshold)
        ))
    {
        return -EFAULT;
    }

    pr_info(
        "tempsensor: ioctl alarm threshold read (%d mC)\n",
        current_threshold
    );

    return 0;
}

static long ioctl_get_alarm_status(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 current_alarm_status;

    (void)file;
    (void)cmd;

    if (arg == 0)
    {
        return -EFAULT;
    }

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    current_alarm_status = alarm_active;

    mutex_unlock(&temperature_mutex);

    if (copy_to_user(
            (__s32 __user *)arg,
            &current_alarm_status,
            sizeof(current_alarm_status)
        ))
    {
        return -EFAULT;
    }

    pr_info(
        "tempsensor: ioctl alarm status read (%d mC)\n",
        current_alarm_status
    );

    return 0;
}

static long ioctl_reset_stats(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 current_temperature;

    (void)file;
    (void)cmd;
    (void)arg;

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    current_temperature = temperature_millicelsius;

    min_recorded_temperature = current_temperature;
    max_recorded_temperature = current_temperature;

    measurement_count = 0;

    mutex_unlock(&temperature_mutex);

    pr_info(
        "tempsensor: statistics reset | "
        "current: %d mC | "
        "min: %d mC | "
        "max: %d mC\n",
        current_temperature,
        current_temperature,
        current_temperature
    );

    return 0;
}

static long ioctl_set_threshold(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    __s32 new_threshold;

    __s32 current_temperature;

    bool current_alarm_active;

    (void)file;
    (void)cmd;

    if (arg == 0)
    {
        return -EFAULT;
    }

    if (copy_from_user(
            &new_threshold,
            (__s32 __user *)arg,
            sizeof(new_threshold)
        ))
    {
        return -EFAULT;
    }

    if (
        new_threshold < MIN_TEMPERATURE_MILLICELSIUS ||
        new_threshold > MAX_TEMPERATURE_MILLICELSIUS
    )
    {
        return -ERANGE;
    }

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    alarm_threshold = new_threshold;

    alarm_active = (temperature_millicelsius >= alarm_threshold);

    current_temperature = temperature_millicelsius;
    current_alarm_active = alarm_active;

    mutex_unlock(&temperature_mutex);

    pr_info(
        "tempsensor: alarm threshold updated | "
        "threshold: %d mC | "
        "current: %d mC | "
        "alarm: %s\n",
        new_threshold,
        current_temperature,
        current_alarm_active ? "ACTIVE" : "INACTIVE"
    );

    return 0;
}

//IOCTL ARRAYS

static const struct tempsensor_ioctl_entry io_read[] ={
    {
        0,
        NULL
    },
    {
        TEMPSENSOR_GET_TEMPERATURE,
        ioctl_get_temperature
    },
    {
        TEMPSENSOR_GET_MIN_TEMPERATURE,
        ioctl_get_min_temperature
    },
    {
        TEMPSENSOR_GET_MAX_TEMPERATURE,
        ioctl_get_max_temperature
    },
    {
        TEMPSENSOR_GET_MIN_RECORDED_TEMPERATURE,
        ioctl_get_min_recorded_temperature
    },
    {
        TEMPSENSOR_GET_MAX_RECORDED_TEMPERATURE,
        ioctl_get_max_recorded_temperature
    },
    {
        TEMPSENSOR_GET_THRESHOLD,
        ioctl_get_threshold
    },
    {
        TEMPSENSOR_GET_ALARM_STATUS,
        ioctl_get_alarm_status
    }
};

static const struct tempsensor_ioctl_entry io[] ={
    {
        0, 
        NULL
    },
    {
        TEMPSENSOR_RESET_STATS,
        ioctl_reset_stats
    }
};

static const struct tempsensor_ioctl_entry io_write[] ={
    {
        0, 
        NULL
    },
    {
        TEMPSENSOR_SET_THRESHOLD,
        ioctl_set_threshold
    }
};

static const struct tempsensor_ioctl_entry *const ioctl_groups[3] = {
    io_read,
    io,
    io_write,
};

static int tempsensor_get_group_index(unsigned int type)
{
    switch(type)
    {
        case TEMPSENSOR_MAGIC_READ:{
            return 0;
        }
        
        case TEMPSENSOR_MAGIC_IO:{
            return 1;
        }
        
        case TEMPSENSOR_MAGIC_WRITE:{
            return 2;
        }

        default:{
            return -1;
        }
    }
}

static const unsigned int ioctl_group_sizes[3] =
{
    ARRAY_SIZE(io_read),
    ARRAY_SIZE(io),
    ARRAY_SIZE(io_write)
};

// FILE OPERATIONS

static const struct file_operations tempsensor_fops =
{
    .owner          = THIS_MODULE,

    .open           = tempsensor_open,
    .release        = tempsensor_release,

    .read           = tempsensor_read,
    .write          = tempsensor_write,

    .llseek         = default_llseek,

    .poll           = tempsensor_poll,

    .unlocked_ioctl = tempsensor_ioctl,
};



// OPEN

static int tempsensor_open(
    struct inode *inode,
    struct file *file
)
{
    struct tempsensor_file_data *data;

    (void)inode;

    data = kzalloc(sizeof(*data), GFP_KERNEL);

    if (data == NULL)
    {
        return -ENOMEM;
    }

    data->last_seen_generation = READ_ONCE(measurement_generation);

    file->private_data = data;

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

    kfree(file->private_data);
    file->private_data = NULL;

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

    __s32 min_temperature;
    __s32 max_temperature;
    __s32 current_threshold;

    unsigned long current_measurement_count;

    bool current_alarm_active;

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

    if(temperature_millicelsius < min_recorded_temperature)
    {
        min_recorded_temperature = temperature_millicelsius;
    }

    if(temperature_millicelsius > max_recorded_temperature)
    {
        max_recorded_temperature = temperature_millicelsius;
    }

    measurement_count++;

    WRITE_ONCE(
        measurement_generation,
        measurement_generation + 1
    );

    alarm_active = (temperature_millicelsius >= alarm_threshold);

    min_temperature = min_recorded_temperature;
    max_temperature = max_recorded_temperature;

    current_threshold = alarm_threshold;

    current_measurement_count = measurement_count;

    current_alarm_active = alarm_active;

    mutex_unlock(&temperature_mutex);

    wake_up_interruptible(&temperature_wait_queue);

    *offset += sizeof(new_temperature);

    pr_info(
    "tempsensor: measurement #%lu | "
    "current: %d mC | "
    "min: %d mC | "
    "max: %d mC | "
    "threshold: %d mC | "
    "alarm: %s\n",
    current_measurement_count,
    new_temperature,
    min_temperature,
    max_temperature,
    current_threshold,
    current_alarm_active ? "ACTIVE" : "INACTIVE"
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
    struct tempsensor_file_data *data;

    __s32 current_temperature;

    unsigned long current_generation;

    data = file->private_data;

    if (data == NULL)
    {
        return -EINVAL;
    }

    (void)offset;

    if (count == 0)
    {
        return 0;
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

    current_generation = measurement_generation;

    mutex_unlock(&temperature_mutex);

    if (copy_to_user(
            user_buffer,
            &current_temperature,
            sizeof(current_temperature)
        ))
    {
        return -EFAULT;
    }

    WRITE_ONCE(
        data->last_seen_generation,
        current_generation
    );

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
    int ioctl_groups_index;
    int ioctl_in_group_index;

    const struct tempsensor_ioctl_entry *entry;

    ioctl_groups_index = 
        tempsensor_get_group_index(_IOC_TYPE(cmd));

    if(ioctl_groups_index < 0 )
    {
        return -ENOTTY;
    }

    ioctl_in_group_index = _IOC_NR(cmd);

    if(ioctl_in_group_index >= ioctl_group_sizes[ioctl_groups_index])
    {
        return -ENOTTY;
    }

    entry = &ioctl_groups[ioctl_groups_index][ioctl_in_group_index];

    if(entry->handler == NULL || entry->cmd != cmd)
    {
        return -ENOTTY;
    }

    return entry->handler(file, cmd, arg);
}

static __poll_t tempsensor_poll(
    struct file *file,
    struct poll_table_struct *wait
)
{
    struct tempsensor_file_data *data;

    __poll_t mask = 0;

    data = file->private_data;

    if (data == NULL)
    {
        return POLLERR;
    }

    poll_wait(file, &temperature_wait_queue, wait);

    if (
        READ_ONCE(measurement_generation) !=
        READ_ONCE(data->last_seen_generation)
    )
    {
        mask |= POLLIN | POLLRDNORM;
    }

    return mask;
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
