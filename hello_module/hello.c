#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>

/*
 * Called when the module is loaded.
*/

static int __init hello_init(void)
{
    pr_info("hello_module: Hello from ARM64 Kernel Module!\n");

    return 0;
}

/*
 * Called when the module is unloaded.
*/

static void __exit hello_exit(void)
{
    pr_info("hello_module: Goodbye from ARM64 Kernel Module!\n");
}

module_init(hello_init);
module_exit(hello_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Stefan");
MODULE_DESCRIPTION("My first ARM64 Linux Kernel Module");
MODULE_VERSION("1.0");
