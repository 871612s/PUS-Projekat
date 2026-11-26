//LINUX
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>

#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>

#include <linux/uaccess.h>
#include <linux/mutex.h>

#include <linux/string.h>

#include <linux/poll.h>
#include <linux/errno.h>

#include <linux/wait.h>
#include <linux/compiler.h>

#include <linux/fcntl.h>
//MYCHARDEV
#include "mychardev_ioctl.h"

#define DEVICE_NAME "mydevice"
#define CLASS_NAME  "mydevice_class"

#define BUFFER_SIZE 256

//VARIABLES
static dev_t mydevice_dev;

static struct cdev mydevice_cdev;

static struct class *mydevice_class;

static struct device *mydevice_device;

static char device_buffer[BUFFER_SIZE];

static size_t buffer_size;

static size_t buffer_limit = BUFFER_SIZE;

static unsigned long buffer_clear_generation;

static DEFINE_MUTEX(buffer_mutex);

static DECLARE_WAIT_QUEUE_HEAD(read_queue);

static DECLARE_WAIT_QUEUE_HEAD(write_queue);

//FUNCTIONS
static int __init mydevice_init(void);

static void __exit mydevice_exit(void);

static int mydevice_open
(
	struct inode *inode, 
	struct file *file
);

static int mydevice_release
(
	struct inode *inode, 
	struct file *file
);

static ssize_t mydevice_write
(
	struct file *file,
	const char __user *user_buffer,
	size_t count,
	loff_t *offset
);

static ssize_t mydevice_read
(
	struct file *file,
	char __user *user_buffer,
	size_t count,
	loff_t *offset
);

static long mydevice_ioctl
(
	struct file* file,
	unsigned int cmd,
	unsigned long arg
);

static __poll_t mydevice_poll
(
    struct file *file,
    struct poll_table_struct *wait
);

static const struct file_operations mydevice_fops = 
{
    .owner   = THIS_MODULE,

    .open    = mydevice_open,
    .release = mydevice_release,

    .read    = mydevice_read,
    .write   = mydevice_write,

    .llseek  = default_llseek,

	.unlocked_ioctl = mydevice_ioctl,

	.poll = mydevice_poll,
};

static int mydevice_open
(
	struct inode *inode, 
	struct file *file
)
{
	(void)inode;
	(void)file;

    pr_info("mydevice: device opened\n");

    return 0;
}

static int mydevice_release
(
	struct inode *inode, 
	struct file *file
)
{
 	(void)inode;
	(void)file;

	pr_info("mydevice: device closed\n");

    return 0;
}

static int __init mydevice_init(void)
{
	int ret;

	ret = alloc_chrdev_region
	(
		&mydevice_dev,
		0,
		1,
		DEVICE_NAME
	);

	if (ret < 0) 
	{
		pr_err("mydevice: failed to allocate device number\n");
		return ret;
	}

	cdev_init(&mydevice_cdev, &mydevice_fops);

	mydevice_cdev.owner = THIS_MODULE;

	ret = cdev_add(&mydevice_cdev, mydevice_dev, 1);

	if (ret < 0)
	{
		goto err_unregister;
	}
	
	mydevice_class = class_create(CLASS_NAME);

	if (IS_ERR(mydevice_class)) 
	{
		ret = PTR_ERR(mydevice_class);
		goto err_cdev;
	}

	mydevice_device = device_create
	(
	mydevice_class,
	NULL,
	mydevice_dev,
	NULL,
	DEVICE_NAME
	);

	if (IS_ERR(mydevice_device)) 
	{
		ret = PTR_ERR(mydevice_device);
		goto err_class;
	}

	pr_info
	(
	"mydevice: registered (major=%d, minor=%d)\n",
	MAJOR(mydevice_dev),
	MINOR(mydevice_dev)
	);

	return 0;

	err_class:
	class_destroy(mydevice_class);

	err_cdev:
	cdev_del(&mydevice_cdev);

	err_unregister:
	unregister_chrdev_region(mydevice_dev, 1);

	return ret;
}

static void __exit mydevice_exit(void)
{
    device_destroy(mydevice_class, mydevice_dev);

    class_destroy(mydevice_class);

    cdev_del(&mydevice_cdev);

    unregister_chrdev_region(mydevice_dev, 1);

    pr_info("mydevice: driver unloaded\n");
}

static ssize_t mydevice_write
(
	struct file *file,
	const char __user *user_buffer,
	size_t count,
	loff_t *offset
)
{
	size_t bytes_to_write;
	size_t position;
	ssize_t ret;

	int wait_ret;

	unsigned long clear_generation;

	if (mutex_lock_interruptible(&buffer_mutex))    
	{
		return -ERESTARTSYS;
	}

loop:

	if (*offset < 0) 
	{
		ret = -EINVAL;
		goto out;
	}

	if (count == 0)
	{
		ret = 0;
		goto out;
	}

	position = (size_t)*offset;

	if (position >= buffer_limit) 
	{
		clear_generation = READ_ONCE(buffer_clear_generation);
		
		mutex_unlock(&buffer_mutex);

		if(file->f_flags & O_NONBLOCK)
		{
			return -EAGAIN;
		}

		wait_ret = wait_event_interruptible(
			write_queue,
			READ_ONCE(buffer_limit) > position ||
			READ_ONCE(buffer_clear_generation) != clear_generation
		);

		if(wait_ret)
		{
			return wait_ret;
		}

		if(mutex_lock_interruptible(&buffer_mutex))
		{
			return -ERESTARTSYS;
		}

		if(READ_ONCE(buffer_clear_generation) != clear_generation)
		{
			*offset = 0;
		}

		goto loop;
	}

	bytes_to_write = min_t
	(
	size_t,
	count,
	buffer_limit - position
	);

	if 
	(
	copy_from_user(
		device_buffer + position,
		user_buffer,
		bytes_to_write
		)
	) 
	{

	ret = -EFAULT;
	goto out;
	}

	*offset += bytes_to_write;
		
	if ((size_t)*offset > buffer_size)
	{
		WRITE_ONCE(buffer_size, (size_t)*offset);
	}

	ret = bytes_to_write;

	pr_info("mydevice: wrote %zu bytes\n", bytes_to_write);

	out:
	mutex_unlock(&buffer_mutex);

	if(ret > 0)
	{
		wake_up_interruptible(&read_queue);
	}

	return ret;
}

static ssize_t mydevice_read
(
	struct file *file,
	char __user *user_buffer,
	size_t count,
	loff_t *offset
)
{
	size_t bytes_to_read;
	size_t position;
	ssize_t ret;
	int wait_ret;

loop:

	if (mutex_lock_interruptible(&buffer_mutex))
	{
		return -ERESTARTSYS;
	}

	if (*offset < 0) 
	{
		ret = -EINVAL;
		goto out;
	}

	if (count == 0) 
	{
		ret = 0;
		goto out;
	}

	position = (size_t)*offset;

	if (position >= buffer_size) 
	{
		if(buffer_size == 0 && position == 0)
		{
			mutex_unlock(&buffer_mutex);

			if(file->f_flags & O_NONBLOCK)
			{
				return -EAGAIN;	
			}
			
			wait_ret = wait_event_interruptible(
				read_queue,
				READ_ONCE(buffer_size) > 0
			);

			if(wait_ret)
			{
				return wait_ret;
			}

			goto loop;
		}

		ret = 0;
		goto out;
	}

	bytes_to_read = min_t
	(
	size_t,
	count,
	buffer_size - position
	);

	if 
	(
		copy_to_user
		(
			user_buffer,
			device_buffer + position,
			bytes_to_read
		)
	) 
	{
		ret = -EFAULT;
		goto out;
	}

	*offset += bytes_to_read;

	ret = bytes_to_read;

	pr_info("mydevice: read %zu bytes\n", bytes_to_read);

	out:
	mutex_unlock(&buffer_mutex);

	return ret;
}

static long mydevice_ioctl
(
	struct file* file,
	unsigned int cmd,
	unsigned long arg
)
{
	(void)file;

	switch(cmd)
	{
		case MYDEVICE_CLEAR:
		{
			if(mutex_lock_interruptible(&buffer_mutex))
			{
				return -ERESTARTSYS;
			}

			memset(device_buffer, 0, sizeof(device_buffer));

			WRITE_ONCE(buffer_size, 0);

			WRITE_ONCE(
				buffer_clear_generation,
				READ_ONCE(buffer_clear_generation) + 1
			);

			mutex_unlock(&buffer_mutex);

			wake_up_interruptible(&write_queue);
			wake_up_interruptible(&read_queue);

			pr_info("mydevice: buffer cleared\n");

			break;
		}
		case MYDEVICE_GET_SIZE:
		{
			if(arg == 0)
			{
				return -EINVAL;//ERROR CODE
			}
			
			if(mutex_lock_interruptible(&buffer_mutex))
			{
				return -ERESTARTSYS;
			}

			__u32 size = (__u32)buffer_size;

			mutex_unlock(&buffer_mutex);

			if
			(
				copy_to_user
				(
					(__u32 __user *)arg,
					&size,
					sizeof(__u32)
				)
			)
			{
				return -EFAULT;
			}

			pr_info("mydevice: read buffer size (%u bytes).\n", size);

			break;
		}
		case MYDEVICE_GET_LIMIT:
		{
			if(arg == 0)
			{
				return -EINVAL;//ERROR CODE
			}
			
			if(mutex_lock_interruptible(&buffer_mutex))
			{
				return -ERESTARTSYS;
			}

			__u32 limit = (__u32)buffer_limit;

			mutex_unlock(&buffer_mutex);

			if
			(
				copy_to_user
				(
					(__u32 __user *)arg,
					&limit,
					sizeof(__u32)
				)
			)
			{
				return -EFAULT;
			}

			pr_info("mydevice: read buffer limit (%u bytes).\n", limit);

			break;
		}
		case MYDEVICE_SET_LIMIT:
		{
			if(arg == 0)
			{
				return -EINVAL;//ERROR CODE
			}

			__u32 limit;

			if(
				copy_from_user
				(
					&limit,
					(__u32 __user *)arg,
					sizeof(__u32)
				)
			)
			{
				return -EFAULT;
			}
			
			if(limit == 0 || limit > BUFFER_SIZE)
			{
				return -EINVAL;
			}

			if(mutex_lock_interruptible(&buffer_mutex))
			{
				return -ERESTARTSYS;

			}

			if (limit < buffer_size)
			{
				mutex_unlock(&buffer_mutex);
				return -EBUSY;
			}

			WRITE_ONCE(buffer_limit, limit);

			mutex_unlock(&buffer_mutex);

			wake_up_interruptible(&write_queue);

			pr_info("mydevice: writen buffer limit (%u bytes).\n", limit);

			break;
		}
		default:
		{
			return -ENOTTY;
		}
	}
	
	return 0;
}

static __poll_t mydevice_poll
(
    struct file *file,
    struct poll_table_struct *wait
)
{
	__poll_t mask = 0;

	poll_wait(file, &read_queue, wait);
	poll_wait(file, &write_queue, wait);

	mutex_lock(&buffer_mutex);

	loff_t position = file->f_pos;

	if(position >= 0 && position < buffer_size)
	{
		mask |= POLLIN | POLLRDNORM;
	}

	if(position >= 0 && position < buffer_limit)
	{
		mask |= POLLOUT | POLLWRNORM;
	}

	mutex_unlock(&buffer_mutex);

	return mask;
}

module_init(mydevice_init);
module_exit(mydevice_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Stefan");
MODULE_DESCRIPTION("Simple ARM64 Character Device Driver");
MODULE_VERSION("1.0");
