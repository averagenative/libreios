/* An ordinary POSIX C program: knows nothing about iOS. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/utsname.h>
int main(int argc, char **argv) {
	int port = atoi(argv[1]), s = socket(AF_INET, SOCK_STREAM, 0), on = 1, hits = 0;
	struct sockaddr_in a; struct utsname u;
	memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(port);
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
	if (bind(s, (void *)&a, sizeof a) || listen(s, 8)) { perror("listen"); return 1; }
	uname(&u); printf("listening on %d\n", port); fflush(stdout);
	for (;;) {
		char req[4096], body[1024]; int c = accept(s, NULL, NULL);
		if (c < 0) continue;
		read(c, req, sizeof req);
		snprintf(body, sizeof body, "<!doctype html><meta name=viewport content='width=device-width'>"
			"<body style='font:20px -apple-system;padding:80px 24px;background:#0E100D;color:#C8D96F'>"
			"<h1>Hello from C main()</h1><p>%s %s, pid %d, request %d</p>", u.sysname, u.machine, getpid(), ++hits);
		dprintf(c, "HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nContent-Length: %zu\r\n\r\n%s", strlen(body), body);
		close(c);
	}
}
