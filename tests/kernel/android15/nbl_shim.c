/*
 * LD_PRELOAD shim to run Android 15's netbpfload on the LineageOS 18.1 test system:
 *  - android_get_device_api_level() returns 35 (netbpfload refuses to run below T/33);
 *  - execve() ends the process with status 0 instead of chaining to the uprobestats and
 *    platform loaders (18.1's bpfloader is not the one netbpfload expects);
 *  - with NBL_UNAME=<release>, uname() reports that release (for boots with uname_release=).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <unistd.h>

int android_get_device_api_level(void) { return 35; }

int execve(const char *path, char *const argv[], char *const envp[])
{
	(void)argv; (void)envp;
	fprintf(stderr, "nbl_shim: netbpfload finished, would exec %s\n", path);
	fflush(stderr);
	_exit(0);
}

int uname(struct utsname *u)
{
	int r = syscall(__NR_uname, u);
	const char *rel = getenv("NBL_UNAME");
	if (!r && rel && *rel) strncpy(u->release, rel, sizeof(u->release) - 1);
	return r;
}
