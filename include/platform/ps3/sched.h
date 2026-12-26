/* zftpd brings its own threads on lv2. Newer ps3dev packages add a sched.h of
 * another library to PSL1GHT's headers, which would hide the newlib one. */
#include <powerpc64-ps3-elf/include/sched.h>
