[![Review Assignment Due Date](https://classroom.github.com/assets/deadline-readme-button-24ddc0f5d75046c5622901739e7c5dd533143b0c8e959d652212380cedb1ea36.svg)](https://classroom.github.com/a/V8dS5v7Z)
# MP3-PageFaultProfiler

Your Name: Ander Liu

Your NetID: anderdl2

## Analysis
### Case Study 1: Thrasing and Locality
* Process 3 & 4 has only 75% page fault count of process 1 & 2. This is because process 4 has locality-based memory access, and it might keep reading the same page. Therefore, there would be fewer page faults occur.
* Besides, the completion time is slightly smaller in process 3 & 4 case

### Case Study 2. Multiprogramming
* QEMU with (4GB memory, 2GB swap, 2 cores): N = [5, 11, 16, 20, 22]
* Running multiple processes simultaneously would increase the usage of the CPU initially. However, when more and more processes are accessing the memory, the page frame available per process decreases, which causes more time would be spent on page fault.
* The total utilization increases as N becomes larger and larger until N=16, but after N=16, CPU utilization starts decreasing due to the memory constraint.
* The completion time is almost the same before N=16, which means that more idle CPU resource has been used. However, after N=16, it hits the memory constraint, so the completion time increases drastically.

## Virtual Memory
* system API used: `<linux/vmalloc.h>`
* use `vzalloc()` and `vfree()` to allocate or free virtual memory
* In order to disable the system swapping out pages, use `SetPageReserved()` & `ClearPageReserved()` to set/reset the PG_reserved bit.

## character device driver
* system API used: `<linux/fs.h>` & `<linux/cdev.h>` & `<linux/mm.h>`
* create device number struct: `MKDEV()`
* register device number: `register_chrdev_region()`
* Initialize: `cdev_init()`
* Add character device to system: `cdev_add()`
* Remove character device from system: `cdev_del()`
* `_cdev_mmap()` is the memory mapping callback function
### _cdev_mmap()
1. use `vmalloc_to_pfn()` to get the **physical** page frame number of a **kernel** **virtual** address
2. use `remap_pfn_range()` to remap a **physical** page frame number to **userspace** **virtual** memory


## REGISTRATION
1. use `list_for_each_entry()` to check whether the PID is repeated
2. if the PCB list is empty, create a work queue job
3. initialize a new struct and insert it into the list to register the process

## UNREGISTRATION
1. use `list_for_each_entry()` to find the calling task
2. use `list_del()` to remove the task from the list
3. use `kfree()` to free the allocated memory
4. if the PCB list is empty, delete the work queue job as well

## Data structure - Augment version of Process Control Block (PCB)
* system API used: `<linux/sched.h>`
* In Linux, `task_struct` is used as PCB
* In addition, these PCBs are indexed by PID to create a linked list
  * system API used: `<linux/list.h>`
  * add: `list_add()`
  * delete: `list_del()`
  * iteration: `list_for_each_entry()`
  * Initialize a new linked list head: `LIST_HEAD()`
  * Initialize a list_head structure: `INIT_LIST_HEAD()`
  * check if a list is empty: `list_empty()`

## Workqueue
* system API used: `<linux/workqueue.h>`
* Create a custom workqueue: `create_workqueue()`
* Delete a custom workqueue: `destroy_workqueue()`
* Initialize a delayed work: `INIT_DELAYED_WORK()`
* Delete work queue job: `cancel_delayed_work_sync()`
* `profile_work_fn()` is the work function that the module wants to schedule in the workqueue
### profile_work_fn()
* use `queue_delayed_work()` to make the work function be scheduled again after another 50ms.
* use `get_cpu_use()` from `"mp3_given.h"` to query the CPU time and page fault for the given PID.
* use `list_for_each_entry()` to iterate all processes, and record the result in the memory buffer.

## Proc Filesystem
* system API used: `<linux/proc_fs.h>`  and `<linux/seq_file.h>`
* I created a function called `_create_procfs()` to handle the creation of proc entries, and another function called `_remove_procfs()` to handle the destruction.
* use `seq_file` to make handling read callback easier
* `status_seq_show()` is the read callback function
* `status_proc_write()` is the write callback function
### _create_procfs()
* use `proc_mkdir_mode()` to create a Proc Filesystem folder `/proc/mp3`
* use `proc_create()` to create a Proc Filesystem folder `/proc/mp3`
### _remove_procfs()
* use `remove_proc_entry()` to remove the proc file entry
### status_seq_show()
* use `seq_printf()` to print to the `seq_file`, and `seq_file` will handle the rest of Proc file operation
### status_proc_write()
* First, use `copy_from_user()` to read data from the user space
* In order to parse the message, use `strsep()` in `<linux/string.h>` to seperate the message by ' '
* And then, use `kstrtoint()` to parse the decimal string
* Finally, call the corresponding function according to the operation character 

## Mutex & Slab
* system API used: `<linux/mutex.h>` and `<linux/slab.h>`
* use `mutex_lock()` and `mutex_unlock()` to lock and unlock the mutex
* use `kmalloc()` and `kfree()` to allocate or free memory
