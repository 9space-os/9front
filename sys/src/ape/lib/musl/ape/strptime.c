/* 9space: musl's strptime for APE, the names of the days and months from ape/strftime.c */
#include <langinfo.h>
extern char *__musl_langinfo(nl_item);
#define nl_langinfo __musl_langinfo
#include "../src/time/strptime.c"
