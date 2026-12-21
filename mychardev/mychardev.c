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

#include <linux/pci.h>
#include <linux/io.h>
#include <linux/workqueue.h>

#include <linux/jiffies.h>
// MYCHARDEV
#include "mychardev_ioctl.h"

#define DEVICE_NAME "tempsensor"
#define CLASS_NAME  "tempsensor_class"

#define MIN_ALLOWED_TEMPERATURE_MILLICELSIUS  (-150000)
#define MAX_ALLOWED_TEMPERATURE_MILLICELSIUS  150000

#define REQUIRED_TEMPERATURE_SPAN_MILLICELSIUS 150000

#define DEFAULT_MIN_TEMPERATURE_MILLICELSIUS   (-30000)
#define DEFAULT_MAX_TEMPERATURE_MILLICELSIUS   120000

// QEMU ivshmem-plain shared-memory protocol (BAR2)

#define TEMPSENSOR_PCI_VENDOR_ID       0x1af4
#define TEMPSENSOR_PCI_DEVICE_ID      0x1110

#define TEMPSENSOR_SHARED_BAR         2
#define TEMPSENSOR_SHARED_SIZE        4096

#define TEMPSENSOR_SHARED_MAGIC       0x54454D50
#define TEMPSENSOR_SHARED_VERSION     1

#define TEMPSENSOR_SHARED_POLL_MS    10

#define SHM_MAGIC_OFFSET              0x00
#define SHM_VERSION_OFFSET            0x04
#define SHM_SEQUENCE_OFFSET           0x08
#define SHM_TEMPERATURE_OFFSET        0x0C

// VARIABLES

static dev_t tempsensor_dev;

static struct cdev tempsensor_cdev;

static struct class *tempsensor_class;

static struct device *tempsensor_device;

static __s32 temperature_millicelsius;

static __s32 min_recorded_temperature;

static __s32 max_recorded_temperature;

static __s32 alarm_threshold = 50000;

static __s32 sensor_min_temperature = DEFAULT_MIN_TEMPERATURE_MILLICELSIUS;

static __s32 sensor_max_temperature = DEFAULT_MAX_TEMPERATURE_MILLICELSIUS;

static u32 last_shared_sequence;

static bool alarm_active;

static u64 measurement_count;

static DEFINE_MUTEX(temperature_mutex);

static DECLARE_WAIT_QUEUE_HEAD(temperature_wait_queue);

static unsigned long measurement_generation = 0;

static u8 __iomem *shared_memory;

static struct delayed_work shared_memory_work;

static bool chrdev_registered;

static bool cdev_added;

static bool class_created;

static bool device_created;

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

static bool tempsensor_read_shared_snapshot(
    u32 *sequence,
    __s32 *temperature
);

static void tempsensor_accept_measurement(
    __s32 input_temperature,
    bool new_shared_update
);

static void tempsensor_shared_memory_work(
    struct work_struct *work
);

static int tempsensor_register_chrdev(void);

static void tempsensor_unregister_chrdev(void);

static int tempsensor_pci_probe(
    struct pci_dev *pdev,
    const struct pci_device_id *id
);

static void tempsensor_pci_remove(
    struct pci_dev *pdev
);

static int tempsensor_initialize_state_from_shared_memory(void);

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

static long ioctl_get_measurement_count(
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

static long ioctl_set_range(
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

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    min_temperature = sensor_min_temperature;

    mutex_unlock(&temperature_mutex);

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

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    max_temperature = sensor_max_temperature;

    mutex_unlock(&temperature_mutex);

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
        "tempsensor: ioctl alarm status read (%d)\n",
        current_alarm_status
    );

    return 0;
}

static long ioctl_get_measurement_count(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    u64 current_measurement_count;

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

    current_measurement_count = measurement_count;

    mutex_unlock(&temperature_mutex);

    if (copy_to_user(
            (__u64 __user *)arg,
            &current_measurement_count,
            sizeof(current_measurement_count)
        ))
    {
        return -EFAULT;
    }

    pr_info(
        "tempsensor: measurement count read (%llu)\n",
        (unsigned long long)current_measurement_count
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
        new_threshold < MIN_ALLOWED_TEMPERATURE_MILLICELSIUS ||
        new_threshold > MAX_ALLOWED_TEMPERATURE_MILLICELSIUS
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

static long ioctl_set_range(
    struct file *file,
    unsigned int cmd,
    unsigned long arg
)
{
    struct tempsensor_range new_range;

    __s32 old_temperature;
    __s32 current_temperature;

    bool temperature_changed;

    (void)file;
    (void)cmd;

    if (arg == 0)
    {
        return -EFAULT;
    }

    if (copy_from_user(
            &new_range,
            (struct tempsensor_range __user *)arg,
            sizeof(new_range)
        ))
    {
        return -EFAULT;
    }

    // Validate absolute minimum and maximum limits.
    if (
        new_range.min_temperature <
            MIN_ALLOWED_TEMPERATURE_MILLICELSIUS ||

        new_range.min_temperature >
            MAX_ALLOWED_TEMPERATURE_MILLICELSIUS ||

        new_range.max_temperature <
            MIN_ALLOWED_TEMPERATURE_MILLICELSIUS ||

        new_range.max_temperature >
            MAX_ALLOWED_TEMPERATURE_MILLICELSIUS
    )
    {
        return -ERANGE;
    }

    // The difference between maximum and minimum must be exactly 150 C.
    if (
        (s64)new_range.max_temperature -
        (s64)new_range.min_temperature !=
        REQUIRED_TEMPERATURE_SPAN_MILLICELSIUS
    )
    {
        return -ERANGE;
    }

    if (mutex_lock_interruptible(&temperature_mutex))
    {
        return -ERESTARTSYS;
    }

    // Save the previous temperature.
    old_temperature = temperature_millicelsius;

    // Update configured sensor boundaries.
    sensor_min_temperature = new_range.min_temperature;
    sensor_max_temperature = new_range.max_temperature;

    // Clamp current temperature to the new range.
    if (temperature_millicelsius < sensor_min_temperature)
    {
        temperature_millicelsius = sensor_min_temperature;
    }
    else if (temperature_millicelsius > sensor_max_temperature)
    {
        temperature_millicelsius = sensor_max_temperature;
    }

    current_temperature = temperature_millicelsius;

    // Start recorded min/max statistics for the new range.
    min_recorded_temperature = current_temperature;
    max_recorded_temperature = current_temperature;

    // Recalculate alarm status.
    alarm_active = (
        temperature_millicelsius >= alarm_threshold
    );

    temperature_changed = (
        old_temperature != current_temperature
    );

    // Notify poll() only if the current temperature changed.
    if (temperature_changed)
    {
        WRITE_ONCE(
            measurement_generation,
            measurement_generation + 1
        );
    }

    mutex_unlock(&temperature_mutex);

    if (temperature_changed)
    {
        wake_up_interruptible(&temperature_wait_queue);
    }

    pr_info(
        "tempsensor: sensor range updated | "
        "min: %d mC | "
        "max: %d mC | "
        "current: %d mC\n",
        new_range.min_temperature,
        new_range.max_temperature,
        current_temperature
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
    },
    {
        TEMPSENSOR_GET_MEASUREMENT_COUNT,
        ioctl_get_measurement_count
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
    },
    {
        TEMPSENSOR_SET_RANGE,
        ioctl_set_range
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
    unsigned int ioctl_in_group_index;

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

// SHARED MEMORY READER

static bool tempsensor_read_shared_snapshot(
    u32 *sequence,
    __s32 *temperature
)
{
    u32 magic;
    u32 version;

    u32 seq_before;
    u32 seq_after;

    u32 raw_temperature;

    if (shared_memory == NULL)
    {
        return false;
    }

    // Read and validate shared-memory magic.
    magic = ioread32(
        shared_memory + SHM_MAGIC_OFFSET
    );

    if (magic != TEMPSENSOR_SHARED_MAGIC)
    {
        return false;
    }

    // Read and validate protocol version.
    version = ioread32(
        shared_memory + SHM_VERSION_OFFSET
    );

    if (version != TEMPSENSOR_SHARED_VERSION)
    {
        return false;
    }

    // Read sequence counter before temperature.
    seq_before = ioread32(
        shared_memory + SHM_SEQUENCE_OFFSET
    );

    // Odd sequence means host update is in progress.
    if (seq_before & 1U)
    {
        return false;
    }

    // Read temperature.
    raw_temperature = ioread32(
        shared_memory + SHM_TEMPERATURE_OFFSET
    );

    // Read sequence counter again.
    seq_after = ioread32(
        shared_memory + SHM_SEQUENCE_OFFSET
    );

    // Reject inconsistent or unfinished snapshot.
    if (
        seq_before != seq_after ||
        (seq_after & 1U)
    )
    {
        return false;
    }

    // Return validated data to the caller.
    *sequence = seq_after;
    *temperature = (__s32)raw_temperature;

    return true;
}

// INITIALIZE SENSOR STATE FROM SHARED MEMORY

static int tempsensor_initialize_state_from_shared_memory(void)
{
    u32 sequence;

    __s32 raw_temperature;
    __s32 initial_temperature;

    // Read the initial temperature from BAR2.
    if (!tempsensor_read_shared_snapshot(
            &sequence,
            &raw_temperature
        ))
    {
        pr_err(
            "tempsensor: no valid initial shared-memory snapshot\n"
        );

        return -EAGAIN;
    }

    // Apply sensor temperature limits.
    initial_temperature = raw_temperature;

    if (initial_temperature < sensor_min_temperature)
    {
        initial_temperature = sensor_min_temperature;
    }

    else if (initial_temperature > sensor_max_temperature)
    {
        initial_temperature = sensor_max_temperature;
    }

    // Initialize the sensor state.
    mutex_lock(&temperature_mutex);

    temperature_millicelsius = initial_temperature;

    min_recorded_temperature = initial_temperature;
    
    max_recorded_temperature = initial_temperature;

    last_shared_sequence = sequence;

    alarm_active = (
        initial_temperature >= alarm_threshold
    );

    // Count the initial snapshot as the first measurement.
    measurement_count = 1;

    mutex_unlock(&temperature_mutex);


    if (raw_temperature != initial_temperature)
    {
        pr_warn(
            "tempsensor: initial temperature clamped | "
            "host: %d mC | sensor: %d mC\n",
            raw_temperature,
            initial_temperature
        );
    }

    pr_info(
        "tempsensor: initial state loaded | "
        "sequence: %u | "
        "temperature: %d mC | "
        "threshold: %d mC | "
        "alarm: %s\n",
        sequence,
        initial_temperature,
        alarm_threshold,
        alarm_active ? "ACTIVE" : "INACTIVE"
    );

    return 0;
}

// ACCEPT NEW MEASUREMENT

static void tempsensor_accept_measurement(
    __s32 input_temperature,
    bool new_shared_update
)
{
    __s32 sensor_temperature = input_temperature;

    bool was_clamped = false;

    mutex_lock(&temperature_mutex);

    // Clamp temperature using the currently configured range.
    if (sensor_temperature < sensor_min_temperature)
    {
        sensor_temperature = sensor_min_temperature;
        was_clamped = true;
    }
    else if (sensor_temperature > sensor_max_temperature)
    {
        sensor_temperature = sensor_max_temperature;
        was_clamped = true;
    }

    temperature_millicelsius = sensor_temperature;

    // Update minimum recorded temperature.
    if (sensor_temperature < min_recorded_temperature)
    {
        min_recorded_temperature = sensor_temperature;
    }

    // Update maximum recorded temperature.
    if (sensor_temperature > max_recorded_temperature)
    {
        max_recorded_temperature = sensor_temperature;
    }

    // Update measurement statistics.
    measurement_count++;

    if (new_shared_update)
    {
        WRITE_ONCE(
            measurement_generation,
            measurement_generation + 1
        );
    }

    // Update alarm status.
    alarm_active = (
        temperature_millicelsius >= alarm_threshold
    );

    mutex_unlock(&temperature_mutex);

    if (was_clamped)
    {
        pr_warn_ratelimited(
            "tempsensor: clamped host value %d mC "
            "to sensor limit %d mC\n",
            input_temperature,
            sensor_temperature
        );
    }

    if (new_shared_update)
    {
        wake_up_interruptible(&temperature_wait_queue);
    }
}

// SHARED MEMORY PERIODIC WORK

static void tempsensor_shared_memory_work(
    struct work_struct *work
)
{
    u32 sequence;

    __s32 temperature;

    bool new_shared_update;

    (void)work;

    if (
    tempsensor_read_shared_snapshot(
        &sequence,
        &temperature
    )
    )
    {
        new_shared_update = sequence != last_shared_sequence;

        if (new_shared_update)
        {
            last_shared_sequence = sequence;
        }

        tempsensor_accept_measurement(
            temperature,
            new_shared_update
        );
    }

    // Schedule the next shared-memory check.
    if (shared_memory != NULL)
    {
        schedule_delayed_work(
            &shared_memory_work,
            msecs_to_jiffies(TEMPSENSOR_SHARED_POLL_MS)
        );
    }
}

// CHARACTER DEVICE REGISTRATION

static int tempsensor_register_chrdev(void)
{
    int ret;

    // Allocate device number.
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

    chrdev_registered = true;

    // Initialize character device.
    cdev_init(&tempsensor_cdev, &tempsensor_fops);

    tempsensor_cdev.owner = THIS_MODULE;

    ret = cdev_add(&tempsensor_cdev, tempsensor_dev, 1);

    if (ret < 0)
    {
        pr_err("tempsensor: failed to add cdev\n");
        goto err_unregister;
    }

    cdev_added = true;

    // Create device class.
    tempsensor_class = class_create(CLASS_NAME);

    if (IS_ERR(tempsensor_class))
    {
        ret = PTR_ERR(tempsensor_class);
        tempsensor_class = NULL;
        goto err_cdev;
    }

    class_created = true;

    // Create /dev/tempsensor.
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
        tempsensor_device = NULL;
        goto err_class;
    }

    device_created = true;

    pr_info(
        "tempsensor: registered (major=%d, minor=%d)\n",
        MAJOR(tempsensor_dev),
        MINOR(tempsensor_dev)
    );

    return 0;


err_class:

    class_destroy(tempsensor_class);
    tempsensor_class = NULL;
    class_created = false;


err_cdev:

    cdev_del(&tempsensor_cdev);
    cdev_added = false;


err_unregister:

    unregister_chrdev_region(tempsensor_dev, 1);
    chrdev_registered = false;

    return ret;
}

static void tempsensor_unregister_chrdev(void)
{
    if (device_created)
    {
        device_destroy(
            tempsensor_class,
            tempsensor_dev
        );

        tempsensor_device = NULL;
        device_created = false;
    }

    if (class_created)
    {
        class_destroy(tempsensor_class);

        tempsensor_class = NULL;
        class_created = false;
    }

    if (cdev_added)
    {
        cdev_del(&tempsensor_cdev);

        cdev_added = false;
    }

    if (chrdev_registered)
    {
        unregister_chrdev_region(
            tempsensor_dev,
            1
        );

        chrdev_registered = false;
    }
}

// PCI PROBE

static int tempsensor_pci_probe(
    struct pci_dev *pdev,
    const struct pci_device_id *id
)
{
    int ret;

    (void)id;

    // Make sure that another sensor is not already mapped.
    if (shared_memory != NULL)
    {
        return -EBUSY;
    }

    // Enable PCI memory resources.
    ret = pci_enable_device_mem(pdev);

    if (ret)
    {
        dev_err(
            &pdev->dev,
            "failed to enable PCI memory device: %d\n",
            ret
        );

        return ret;
    }

    // Verify that BAR2 is a memory resource.
    if (
        !(pci_resource_flags(
            pdev,
            TEMPSENSOR_SHARED_BAR
        ) & IORESOURCE_MEM)
    )
    {
        dev_err(
            &pdev->dev,
            "BAR2 is not a memory resource\n"
        );

        ret = -ENODEV;
        goto err_disable;
    }

    // Verify BAR2 size.
    if (
        pci_resource_len(
            pdev,
            TEMPSENSOR_SHARED_BAR
        ) < TEMPSENSOR_SHARED_SIZE
    )
    {
        dev_err(
            &pdev->dev,
            "BAR2 is too small\n"
        );

        ret = -EINVAL;
        goto err_disable;
    }

    // Reserve BAR2.
    ret = pci_request_region(
        pdev,
        TEMPSENSOR_SHARED_BAR,
        DEVICE_NAME
    );

    if (ret)
    {
        dev_err(
            &pdev->dev,
            "failed to reserve BAR2: %d\n",
            ret
        );

        goto err_disable;
    }

    // Map BAR2 into kernel virtual address space.
    shared_memory = pci_iomap(
        pdev,
        TEMPSENSOR_SHARED_BAR,
        0
    );

    if (shared_memory == NULL)
    {
        dev_err(
            &pdev->dev,
            "failed to map BAR2\n"
        );

        ret = -ENOMEM;
        goto err_release_region;
    }

    // Store PCI device data.
    pci_set_drvdata(
        pdev,
        shared_memory
    );

    // Initialize sensor state from shared memory.
    ret = tempsensor_initialize_state_from_shared_memory();

    if (ret)
    {
        goto err_unmap;
    }

    // Initialize periodic shared-memory worker.
    INIT_DELAYED_WORK(
        &shared_memory_work,
        tempsensor_shared_memory_work
    );

    // Register /dev/tempsensor.
    ret = tempsensor_register_chrdev();

    if (ret)
    {
        goto err_unmap;
    }

    // Start periodic shared-memory reading.
    schedule_delayed_work(
        &shared_memory_work,
        msecs_to_jiffies(TEMPSENSOR_SHARED_POLL_MS)
    );

    dev_info(
        &pdev->dev,
        "ivshmem BAR2 mapped: %llu bytes; /dev/%s registered\n",
        (unsigned long long)pci_resource_len(
            pdev,
            TEMPSENSOR_SHARED_BAR
        ),
        DEVICE_NAME
    );

    return 0;

err_unmap:

    pci_set_drvdata(pdev, NULL);

    pci_iounmap(pdev, shared_memory);
    shared_memory = NULL;


err_release_region:

    pci_release_region(
        pdev,
        TEMPSENSOR_SHARED_BAR
    );


err_disable:

    pci_disable_device(pdev);

    return ret;
}

// PCI REMOVE

static void tempsensor_pci_remove(
    struct pci_dev *pdev
)
{
    // Stop periodic shared-memory polling.
    cancel_delayed_work_sync(&shared_memory_work);

    // Unregister /dev/tempsensor.
    tempsensor_unregister_chrdev();

    // Unmap BAR2.
    if (shared_memory != NULL)
    {
        pci_iounmap(pdev, shared_memory);
        shared_memory = NULL;
    }

    // Clear stored PCI device data.
    pci_set_drvdata(pdev, NULL);

    // Release BAR2.
    pci_release_region(
        pdev,
        TEMPSENSOR_SHARED_BAR
    );

    // Disable PCI device.
    pci_disable_device(pdev);

    dev_info(
        &pdev->dev,
        "ivshmem device removed\n"
    );
}

// PCI DEVICE ID TABLE

static const struct pci_device_id tempsensor_pci_ids[] =
{
    {
        PCI_DEVICE(
            TEMPSENSOR_PCI_VENDOR_ID,
            TEMPSENSOR_PCI_DEVICE_ID
        )
    },
    { 0, }
};

MODULE_DEVICE_TABLE(pci, tempsensor_pci_ids);

// PCI DRIVER

static struct pci_driver tempsensor_pci_driver =
{
    .name       = "tempsensor_ivshmem",
    .id_table   = tempsensor_pci_ids,
    .probe      = tempsensor_pci_probe,
    .remove     = tempsensor_pci_remove,
};

// INIT

static int __init tempsensor_init(void)
{
    int ret;

    ret = pci_register_driver(&tempsensor_pci_driver);

    if (ret)
    {
        pr_err(
            "tempsensor: failed to register PCI driver: %d\n",
            ret
        );

        return ret;
    }

    pr_info("tempsensor: PCI driver registered\n");

    return 0;
}

// EXIT

static void __exit tempsensor_exit(void)
{
    pci_unregister_driver(&tempsensor_pci_driver);

    pr_info("tempsensor: PCI driver unloaded\n");
}


module_init(tempsensor_init);
module_exit(tempsensor_exit);


MODULE_LICENSE("GPL");
MODULE_AUTHOR("Stefan");
MODULE_DESCRIPTION("Temperature Sensor Character Device Driver");
MODULE_VERSION("1.0");
