/* asuid <uid> <cmd> [args...]: run a command as another uid/gid (no su on userdebug builds). */
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	if (argc < 3) { fprintf(stderr, "usage: asuid <uid> <cmd> [args...]\n"); return 2; }
	uid_t id = (uid_t)atoi(argv[1]);
	gid_t inet = 3003;	/* AID_INET: Android allows AF_INET sockets only to this group */
	if (setgroups(1, &inet) || setresgid(id, id, id) || setresuid(id, id, id)) { perror("asuid"); return 2; }
	execvp(argv[2], argv + 2);
	perror(argv[2]);
	return 127;
}
