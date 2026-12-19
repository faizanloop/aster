#define _GNU_SOURCE
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <stdio.h>
#include <errno.h>
int main(void){
  char *m=mmap(0,8192,3,MAP_ANONYMOUS|MAP_PRIVATE,-1,0);
  if(m==MAP_FAILED)return 1;
  if(mprotect(m+4096,4096,PROT_NONE))return 2;
  if(syscall(SYS_write,1,m+4090,8)!=-1||errno!=14)return 3;
  if(syscall(SYS_write,1,(void*)0x100000,16)!=-1||errno!=14)return 4;
  if(syscall(SYS_read,0,(void*)~0UL,12)!=-1||errno!=14)return 5;
  if(syscall(SYS_getrandom,m+4094,7,0)!=-1||errno!=14)return 6;
  if(syscall(SYS_mprotect,0x100000,4096,3)!=-1)return 7;
  printf("checked %d invalid spans\n",5);
  return 0;
}
