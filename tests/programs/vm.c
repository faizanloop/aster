#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <string.h>
#include <errno.h>
int main(void) {
  unsigned char *a = mmap(0,12288,PROT_WRITE|PROT_READ,MAP_ANONYMOUS|MAP_PRIVATE,-1,0);
  if (a==MAP_FAILED)return 1;
  memset(a,45,12288);
  unsigned char *b = mmap(a+12288,4096,3,MAP_ANONYMOUS|MAP_PRIVATE|MAP_FIXED_NOREPLACE,-1,0);
  if (b==MAP_FAILED)return 2;
  b[0]=210;
  if(mremap(a,12288,16384,0)!=MAP_FAILED || a[55]!=45)return 3;
  unsigned char *p=mremap(a,12288,4*1024*1024,MREMAP_MAYMOVE);
  if(p==MAP_FAILED || p==a)return 4;
  printf("changed %d %d %d %d\n",p[0],p[12287],p[12345],*b);
  if(mprotect(p,4096,7)!=-1 || errno!=EACCES)return 5;
  if(madvise(p,4096,MADV_DONTNEED)!=0 || p[9])return 6;
  if(mremap(p,4*1024*1024,8192,0)!=p)return 7;
  if(munmap(p,8192))return 8;
  printf("resize verified %d\n",*b);
  return 0;
}
