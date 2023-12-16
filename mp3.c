#define LINUX

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/list.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/proc_fs.h>
#include <linux/sched.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/vmalloc.h>
#include <linux/workqueue.h>
#include "mp3_given.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Ander Liu <anderdl2@illinois.edu>");
MODULE_DESCRIPTION("CS-423 MP3");

#define DEBUG 1

// how many pages do we actually vmalloc
#define NPAGES 128

// augment the PCB
struct mp3_task_struct {
	struct task_struct* linux_task;
	struct list_head list;
	pid_t pid;
};

static unsigned long *vmalloc_area;
static struct cdev mmap_cdev;
struct workqueue_struct *profile_wq;
struct delayed_work profile_dwork;
LIST_HEAD(head);						// pcb list
DEFINE_MUTEX(mutex_head);
int profile_idx;

// work function
static void profile_work_fn(struct work_struct *work)
{
	unsigned long min_flt_cnt = 0;
	unsigned long maj_flt_cnt = 0;
	unsigned long cpu_time = 0;
	struct mp3_task_struct* pos;

	// fire again after another 1/20 seconds
	unsigned long delay = msecs_to_jiffies(50);
	queue_delayed_work(profile_wq, &profile_dwork, delay);

	mutex_lock(&mutex_head);
	list_for_each_entry(pos, &head, list) {
		unsigned long min_flt, maj_flt, utime, stime;

		if (get_cpu_use(pos->pid, &min_flt, &maj_flt, &utime, &stime) == 0) {
			min_flt_cnt += min_flt;
			maj_flt_cnt += maj_flt;
			cpu_time += utime + stime;
		}
	}
	mutex_unlock(&mutex_head);

	vmalloc_area[profile_idx] = jiffies;
	vmalloc_area[profile_idx+1] = min_flt_cnt;
	vmalloc_area[profile_idx+2] = maj_flt_cnt;
	vmalloc_area[profile_idx+3] = cpu_time;
	profile_idx += 4;
	profile_idx = profile_idx % (NPAGES * PAGE_SIZE);
}

void op_registration(int PID) {
	struct mp3_task_struct *pos, *pcb;

	mutex_lock(&mutex_head);	// LOCK

	// check duplication
	list_for_each_entry(pos, &head, list) {
		if (pos->pid == PID) {
			pr_warn("repeated PIDs error\n");
			goto out;
		}
	}

	// if list is empty, create work queue job
	if (list_empty(&head)) {
		queue_delayed_work(profile_wq, &profile_dwork, 0);
	}

	// register process
	pcb = kmalloc(sizeof(struct mp3_task_struct), GFP_KERNEL);	// allocate and initialize a new mp2_task_struct
	pcb->linux_task = find_task_by_pid(PID);
	INIT_LIST_HEAD(&(pcb->list));
	pcb->pid = PID;
	list_add(&(pcb->list), &head);	// insert the new structure into the list of tasks

out:
	mutex_unlock(&mutex_head);	// UNLOCK
}

void op_unregistration(int PID) {
	struct mp3_task_struct* pos;

	mutex_lock(&mutex_head);	// LOCK
	// find the calling task
	list_for_each_entry(pos, &head, list) {
		if (pos->pid == PID) {
			list_del(&(pos->list));	// remove the task from the list
			kfree(pos);				// free data structures allocated
			break;
		}
	}

	// if list is empty, delete work queue job
	if (list_empty(&head)) {
		cancel_delayed_work_sync(&profile_dwork);
	}

	mutex_unlock(&mutex_head);	// UNLOCK
}

// callback functions for read
int status_seq_show(struct seq_file *m, void *v)
{
	struct mp3_task_struct* pos;

	mutex_lock(&mutex_head);	// LOCK
	list_for_each_entry(pos, &head, list) {
		seq_printf(m, "%d\n", pos->pid);
	}
	mutex_unlock(&mutex_head);	// UNLOCK

	return 0;
}

int _status_proc_open(struct inode* inode, struct file* file)
{
	return single_open(file, status_seq_show, NULL);
}

// callback functions for write
static ssize_t status_proc_write(struct file *file, const char __user *buf,
	size_t size, loff_t *ppos)
{
	int PID;

	char* buf_str = kmalloc(size* sizeof(char), GFP_KERNEL);

	if (copy_from_user(buf_str, buf, size)) {
		pr_warn("copy_from_user error\n");
		goto out;
	}
	buf_str[size-1] = '\0';	// The string must be null-terminated

	switch (buf_str[0]) {	// separate each type of message
	case 'R':
		// parse the message
		strsep(&buf_str, " ");
		if (kstrtoint(strsep(&buf_str, " "), 10, &PID)) {
			pr_warn("kstrtoint error\n");
			goto out;
		}

		op_registration(PID);

		break;
	case 'U':
		// parse the message
		strsep(&buf_str, " ");
		if (kstrtoint(strsep(&buf_str, " "), 10, &PID)) {
			pr_warn("kstrtoint error\n");
			goto out;
		}

		op_unregistration(PID);

		break;
	default:
		break;
	}

out:
	kfree(buf_str);
	return size;
}

static const struct proc_ops status_proc_ops = {
	.proc_open		= _status_proc_open,
	.proc_read		= seq_read,
	.proc_write		= status_proc_write,
	.proc_lseek		= seq_lseek,
	.proc_release	= single_release,
};

// creation of proc entries
int __init _create_procfs(void)
{
	struct proc_dir_entry *entry;

	// create a Proc Filesystem folder /proc/mp3
	entry = proc_mkdir_mode("mp3", 0666, NULL);
	if (!entry)
		return -ENOMEM;

	// create the file /proc/mp3/status
	entry = proc_create("status", 0666, entry, &status_proc_ops);
	if (!entry) {
		remove_proc_entry("mp3", NULL);
		return -ENOMEM;
	}

	return 0;
}

// destruction of proc entries
void __exit _remove_procfs(void)
{
	remove_proc_entry("mp3/status", NULL);
	remove_proc_entry("mp3", NULL);
}

int _cdev_open(struct inode* inode, struct file* file) {
	return 0;
}

int _cdev_release(struct inode* inode, struct file* file) {
	return 0;
}

int _cdev_mmap(struct file *file, struct vm_area_struct *vma) {
	int i, err;
	long length = vma->vm_end - vma->vm_start;
	unsigned long pfn;

	if (length > NPAGES * PAGE_SIZE) {
		return -1;
	}

	// map pages individually
	for (i = 0; i < length; i += PAGE_SIZE) {
		// get physical page addr of kernel virtual page
		pfn = vmalloc_to_pfn(vmalloc_area + i/sizeof(unsigned long));
		// map user virtual page to physical page
		err = remap_pfn_range(vma, vma->vm_start+i, pfn, PAGE_SIZE, PAGE_SHARED);
		if (err < 0) {
			return err;
		}
	}

	return 0;
}

static const struct file_operations cdev_fops = {
	.open		= _cdev_open,
	.release 	= _cdev_release,
	.mmap		= _cdev_mmap,
	.owner 		= THIS_MODULE,
};

// mp1_init - Called when module is loaded
int __init mp3_init(void)
{
	int i, err;
	dev_t dev = MKDEV(423, 0);

	#ifdef DEBUG
	printk(KERN_ALERT "MP3 MODULE LOADING\n");
	#endif
	// Insert your code here ...
	pr_warn("Hello, world\n");

	profile_idx = 0;

	// PAGE_SIZE is 4096
	vmalloc_area = vzalloc(NPAGES * PAGE_SIZE);	// 128 x 4 KB
	if (!vmalloc_area) {	// if vmalloc_area is NULL
		pr_warn("vmalloc error\n");
		return -1;
	}

	// mark pages as reserved
	for (i = 0; i < NPAGES * PAGE_SIZE; i += PAGE_SIZE) {
		SetPageReserved(vmalloc_to_page(vmalloc_area + i/sizeof(unsigned long)));
	}

	// register a range of device numbers
	err = register_chrdev_region(dev, 1, "CS-423 MP3");
	if (err < 0) {
		return err;
	}

	// Initialize data structure
	cdev_init(&mmap_cdev, &cdev_fops);

	// Add to the kernel
	err = cdev_add(&mmap_cdev, dev, 1);
	if (err < 0) {
		return err;
	}

	profile_wq = create_workqueue("profile_wq");
	INIT_DELAYED_WORK(&profile_dwork, profile_work_fn);

	_create_procfs();

	printk(KERN_ALERT "MP3 MODULE LOADED\n");
	return 0;
}

// mp1_exit - Called when module is unloaded
void __exit mp3_exit(void)
{
	int i;
	struct mp3_task_struct* pos;

	#ifdef DEBUG
	printk(KERN_ALERT "MP3 MODULE UNLOADING\n");
	#endif
	// Insert your code here ...
	pr_warn("Goodbye\n");

	_remove_procfs();

	cancel_delayed_work_sync(&profile_dwork);
	destroy_workqueue(profile_wq);

	// releasing resources
	mutex_lock(&mutex_head);	// LOCK
	list_for_each_entry(pos, &head, list) {
		struct mp3_task_struct* pos_del = pos;

		pos = list_prev_entry(pos, list);

		list_del(&(pos_del->list));
		kfree(pos_del);
	}
	mutex_unlock(&mutex_head);	// UNLOCK

	// Delete from the kernel
	cdev_del(&mmap_cdev);

	// clear reservation on pages and free mem
	for (i = 0; i < NPAGES * PAGE_SIZE; i += PAGE_SIZE) {
		ClearPageReserved(vmalloc_to_page(vmalloc_area + i/sizeof(unsigned long)));
	}
	vfree(vmalloc_area);

	printk(KERN_ALERT "MP3 MODULE UNLOADED\n");
}

// Register init and exit funtions
module_init(mp3_init);
module_exit(mp3_exit);
