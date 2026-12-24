/* SPDX-License-Identifier: MIT */
/* Optional freestanding string operations used by LittleFS. Memory operations
 * already use the target's checked ROM bindings. These never allocate or print. */
#include <string.h>
size_t strspn(const char *text,const char *set)
{
    size_t n=0;
    for(;text[n];++n){const char *p=set;while(*p && *p!=text[n])++p;if(!*p)break;}
    return n;
}
size_t strcspn(const char *text,const char *set)
{
    size_t n=0;
    for(;text[n];++n){const char *p=set;while(*p && *p!=text[n])++p;if(*p)break;}
    return n;
}
char *strchr(const char *text,int character)
{
    unsigned char c=(unsigned char)character;
    for(;;++text){if((unsigned char)*text==c)return (char *)text;if(!*text)return 0;}
}
char *strcpy(char *destination,const char *source)
{ char *start=destination;do{*destination++=*source;}while(*source++);return start; }
