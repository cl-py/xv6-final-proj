#include "types.h"
#include "x86.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"

int
sys_fork(void)
{
  return fork();
}

int
sys_exit(void)
{
  exit();
  return 0;  // not reached
}

int
sys_wait(void)
{
  return wait();
}

int
sys_kill(void)
{
  int pid;

  if(argint(0, &pid) < 0)
    return -1;
  return kill(pid);
}

int
sys_getpid(void)
{
  return proc->pid;
}

addr_t
sys_sbrk(void)
{
  addr_t addr;
  addr_t n;

  argaddr(0, &n);
  addr = proc->sz;
  if(growproc(n) < 0)
    return -1;
  return addr;
}

int
sys_sleep(void)
{
  int n;
  uint ticks0;

  if(argint(0, &n) < 0)
    return -1;
  acquire(&tickslock);
  ticks0 = ticks;
  while(ticks - ticks0 < n){
    if(proc->killed){
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

// return how many clock tick interrupts have occurred
// since start.
int
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

#define MMAP_FAILED ((~0lu))
addr_t
sys_mmap(void)
{
  int fd, flags;
  // collect user args
  if(argint(0,&fd) < 0 || argint(1,&flags) < 0)
    return MMAP_FAILED;

  // make sure eager mapping requested, modify for pt2 to check for lazy
  if (flags == 1){
  	return MMAP_FAILED;
  }
  // get current process for struct access.
  struct proc *p = proc;

  // check validity of file descriptor.
  if (fd < 0 || fd >= NOFILE || p->ofile[fd] == 0){
	  return MMAP_FAILED;
  }

  struct file *f = p->ofile[fd];
  if (f->type != FD_INODE){
	  return MMAP_FAILED;
  }

  int filesize;
  ilock(f->ip);
  filesize = f->ip->size;
  iunlock(f->ip);

  if (filesize <= 0){
	  return MMAP_FAILED;
  }

  addr_t addr = (addr_t)p->mmaptop;
  uint sz_rounded = PGROUNDUP(filesize);

  for(uint i = 0; i < sz_rounded; i += PGSIZE){
	  char *pa = kalloc();
	  if (pa == 0){
		  return MMAP_FAILED;
	  }
	  memset(pa,0,PGSIZE);

	  if (mappages(p->pgdir, (char*)(addr+i), PGSIZE, V2P(pa), PTE_W | PTE_U) < 0){
		  return MMAP_FAILED;
	  }
  }

  ilock(f->ip);
  readi(f->ip, (char*)addr, 0, filesize);
  iunlock(f->ip);

  int i = p->mmapcount;
  if (i < 10){
	  p->mmaps[i].fd = fd;
	  p->mmaps[i].start = addr;
	  p->mmapcount++;
  }
  p->mmaptop += sz_rounded;
  return addr;
}

int
handle_pagefault(addr_t va)
{
  // TODO: your code here
  return 0;
}
