#include "apetest.h"

/*
 * 9front-ng: descriptors over a PF_UNIX socket (sendmsg/recvmsg,
 * SCM_RIGHTS: Wayland's way to hand over shared memory): a child connects
 * and sends a memfd with some data; the parent takes the data in two
 * reads (the rest waits in the pipe: poll says so), maps the memfd and
 * sees the child's bytes; a plain write reads as plain data
 */
CASE(scm, "SCM_RIGHTS")
{
	struct sockaddr_un a;
	struct msghdr m;
	struct iovec iov;
	struct cmsghdr *c;
	struct pollfd pf;
	char buf[64], cbuf[CMSG_SPACE(sizeof(int))];
	char *p;
	int s, cs, fd, st, mfd;
	pid_t pid;

	memset(&a, 0, sizeof a);
	a.sun_family = AF_UNIX;
	strcpy(a.sun_path, "/tmp/apegnutest.sock");
	s = socket(AF_UNIX, SOCK_STREAM, 0);
	if(s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 1) < 0){
		check("PF_UNIX socket, bind, listen", 0, "%s", strerror(errno));
		return;
	}
	switch(pid = fork()){
	case -1:
		check("fork", 0, "%s", strerror(errno));
		return;
	case 0:
		cs = socket(AF_UNIX, SOCK_STREAM, 0);
		if(cs < 0 || connect(cs, (struct sockaddr *)&a, sizeof a) < 0)
			_exit(1);
		mfd = memfd_create("scm", 0);
		if(mfd < 0 || ftruncate(mfd, 4096) < 0)
			_exit(2);
		p = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, mfd, 0);
		if(p == MAP_FAILED)
			_exit(3);
		strcpy(p, "through the socket");
		memset(&m, 0, sizeof m);
		iov.iov_base = "0123456789abcdef";
		iov.iov_len = 16;
		m.msg_iov = &iov;
		m.msg_iovlen = 1;
		m.msg_control = cbuf;
		m.msg_controllen = sizeof cbuf;
		c = CMSG_FIRSTHDR(&m);
		c->cmsg_level = SOL_SOCKET;
		c->cmsg_type = SCM_RIGHTS;
		c->cmsg_len = CMSG_LEN(sizeof(int));
		memcpy(CMSG_DATA(c), &mfd, sizeof(int));
		if(sendmsg(cs, &m, MSG_NOSIGNAL) != 16)
			_exit(4);
		if(write(cs, "plain", 5) != 5)
			_exit(5);
		/* the parent has it: this one's descriptor and mapping may go */
		read(cs, buf, 1);
		_exit(0);
	}
	fd = accept(s, NULL, NULL);
	check("accept", fd >= 0, "%s", strerror(errno));
	if(fd < 0)
		return;
	memset(&m, 0, sizeof m);
	iov.iov_base = buf;
	iov.iov_len = 10;
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	m.msg_control = cbuf;
	m.msg_controllen = sizeof cbuf;
	check("recvmsg: 10 of the 16 bytes", recvmsg(fd, &m, MSG_CMSG_CLOEXEC) == 10 && memcmp(buf, "0123456789", 10) == 0, NULL);
	c = CMSG_FIRSTHDR(&m);
	mfd = -1;
	if(c != NULL && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len == CMSG_LEN(sizeof(int)))
		memcpy(&mfd, CMSG_DATA(c), sizeof(int));
	check("SCM_RIGHTS: a descriptor came", mfd >= 0, NULL);
	pf.fd = fd;
	pf.events = POLLIN;
	pf.revents = 0;
	check("poll: the rest is there", poll(&pf, 1, 1000) == 1 && (pf.revents & POLLIN), NULL);
	m.msg_control = NULL;
	m.msg_controllen = 0;
	iov.iov_len = sizeof buf;
	check("recvmsg: the other 6", recvmsg(fd, &m, 0) == 6 && memcmp(buf, "abcdef", 6) == 0, NULL);
	check("recvmsg of a plain write: its data", recvmsg(fd, &m, 0) == 5 && memcmp(buf, "plain", 5) == 0, NULL);
	if(mfd >= 0){
		p = mmap(NULL, 4096, PROT_READ, MAP_SHARED, mfd, 0);
		check("the passed memfd maps the sender's memory", p != MAP_FAILED && strcmp(p, "through the socket") == 0, NULL);
		if(p != MAP_FAILED)
			munmap(p, 4096);
		close(mfd);
	}
	write(fd, "x", 1);
	waitpid(pid, &st, 0);
	check("the sender", WIFEXITED(st) && WEXITSTATUS(st) == 0, "%#x", st);
	close(fd);
	close(s);
	unlink("/tmp/apegnutest.sock");
}

/*
 * 9space: two sockets with the same last element are two (their entries in
 * /srv were one: dune's in each directory), a relative path is the one at
 * bind; accept on a socket whose entry is gone fails (it looped)
 */
CASE(unixnames, "AF_UNIX addresses")
{
	static char *dir[2] = {"/tmp/apeun1", "/tmp/apeun2"};
	struct sockaddr_un a;
	char c, path[64], cwd[256];
	int i, s[2], cs, fd, st;
	pid_t pid;

	if(getcwd(cwd, sizeof cwd) == NULL)
		strcpy(cwd, "/");
	for(i = 0; i < 2; i++){
		mkdir(dir[i], 0777);
		memset(&a, 0, sizeof a);
		a.sun_family = AF_UNIX;
		strcpy(a.sun_path, i == 0 ? "/tmp/apeun1/s" : "./x/../s");
		if(chdir(dir[i]) < 0 || (s[i] = socket(AF_UNIX, SOCK_STREAM, 0)) < 0 ||
		    bind(s[i], (struct sockaddr *)&a, sizeof a) < 0 || chdir(cwd) < 0 || listen(s[i], 1) < 0){
			check("two Unix sockets", 0, "%s", strerror(errno));
			return;
		}
	}
	for(i = 0; i < 2; i++){
		if((pid = fork()) == 0){
			snprintf(a.sun_path, sizeof a.sun_path, "%s/s", dir[i]);
			cs = socket(AF_UNIX, SOCK_STREAM, 0);
			if(cs < 0 || connect(cs, (struct sockaddr *)&a, sizeof a) < 0)
				_exit(1);
			c = '0' + i;
			write(cs, &c, 1);
			read(cs, &c, 1);
			_exit(0);
		}
		alarm(20);	/* the wrong socket: accept waits */
		fd = accept(s[i], NULL, NULL);
		c = 0;
		if(fd >= 0)
			read(fd, &c, 1);
		alarm(0);
		check(i == 0 ? "Unix sockets of one name: the first" : "Unix sockets of one name: the second",
			c == '0' + i, "%d %#x %s", fd, c, strerror(errno));
		if(fd >= 0){
			write(fd, "x", 1);
			close(fd);
		}
		waitpid(pid, &st, 0);
	}
	/* the entries go: nobody can connect any more */
	{
		DIR *d;
		struct dirent *e;

		if((d = opendir("/srv")) != NULL){
			while((e = readdir(d)) != NULL)
				if(strncmp(e->d_name, "UD.", 3) == 0 && strlen(e->d_name) == 3+16+2 && strcmp(e->d_name+3+16, ".s") == 0){
					snprintf(path, sizeof path, "/srv/%s", e->d_name);
					unlink(path);
				}
			closedir(d);
		}
	}
	alarm(20);
	errno = 0;
	fd = accept(s[0], NULL, NULL);
	alarm(0);
	check("accept, the socket's entry gone", fd == -1 && errno == EINVAL, "%d %s", fd, strerror(errno));
	{
		struct stat d;

		i = stat("/tmp/apeun1/s", &d) == 0 && chmod("/tmp/apeun1/s", 0600) == 0 && unlink("/tmp/apeun1/s") == 0;	/* not the second: it was given through ./x, which does not exist */
		check("a Unix socket's name is a file", i, "%s", strerror(errno));
	}
	for(i = 0; i < 2; i++){
		close(s[i]);
		rmdir(dir[i]);
	}
}

static int npipe;
static void onpipe(int s) { (void)s; npipe++; }

/* a write to a pipe whose reader is gone: SIGPIPE, but not with MSG_NOSIGNAL (libwayland's sends) */
CASE(nosignal, "MSG_NOSIGNAL, SIGPIPE")
{
	struct msghdr m;
	struct iovec iov;
	int p[2], n, e;

	if(pipe(p) < 0){
		check("pipe", 0, "%s", strerror(errno));
		return;
	}
	close(p[0]);
	signal(SIGPIPE, SIG_DFL);
	n = send(p[1], "x", 1, MSG_NOSIGNAL);
	e = errno;
	check("send with MSG_NOSIGNAL to a gone reader: EPIPE, alive", n == -1 && e == EPIPE, "%d %s", n, strerror(e));
	memset(&m, 0, sizeof m);
	iov.iov_base = "y";
	iov.iov_len = 1;
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	n = sendmsg(p[1], &m, MSG_NOSIGNAL);
	e = errno;
	check("sendmsg with MSG_NOSIGNAL: EPIPE, alive", n == -1 && e == EPIPE, "%d %s", n, strerror(e));
	signal(SIGPIPE, onpipe);
	n = send(p[1], "z", 1, 0);
	check("send without it: SIGPIPE", n == -1 && npipe == 1, "%d, %d signals", n, npipe);
	signal(SIGPIPE, SIG_DFL);
	close(p[1]);
}

static void
noexit(void)
{
}

NETCASE(sockets, "sockets")
{
	struct sockaddr_in a, b;
	struct pollfd p;
	struct msghdr m;
	struct iovec v[2];
	char buf[64], big[3000];
	int s, c, n, len, v1, sv[2], i;

	s = socket(AF_INET, SOCK_DGRAM, 0);
	a = loop(0);
	len = sizeof a;
	n = bind(s, &a, sizeof a);
	if(n == 0)
		n = getsockname(s, &a, &len);
	check("udp bind", n == 0 && ntohs(a.sin_port) != 0, "%s", strerror(errno));
	if(n != 0)
		return;	/* no loopback here */
	c = socket(AF_INET, SOCK_DGRAM, 0);
	n = sendto(c, "one", 3, 0, &a, sizeof a);
	check("udp sendto", n == 3, "%d %s", n, strerror(errno));
	len = sizeof b;
	n = recvfrom(s, buf, sizeof buf, 0, &b, &len);
	check("udp recvfrom", n == 3 && memcmp(buf, "one", 3) == 0 && len == sizeof b && b.sin_addr.s_addr == htonl(0x7f000001), "%d %d %s", n, len, strerror(errno));
	n = sendto(s, "back", 4, 0, &b, sizeof b);
	check("udp answer", n == 4 && recv(c, buf, sizeof buf, 0) == 4 && memcmp(buf, "back", 4) == 0, "%d %s", n, strerror(errno));
	sendto(c, "first", 5, 0, &a, sizeof a);
	sendto(c, "", 0, 0, &a, sizeof a);
	sendto(c, "third", 5, 0, &a, sizeof a);
	p.fd = s;
	p.events = POLLIN;
	n = poll(&p, 1, 5000);
	check("udp poll", n == 1 && (p.revents & POLLIN), "%d %x", n, p.revents);
	n = recv(s, buf, 2, MSG_PEEK);
	check("udp peek", n == 2 && memcmp(buf, "fi", 2) == 0, "%d", n);
	n = recv(s, buf, 2, 0);
	check("udp cut", n == 2, "%d", n);
	n = recv(s, buf, sizeof buf, 0);
	check("udp empty datagram", n == 0, "%d", n);
	n = recv(s, buf, sizeof buf, 0);
	check("udp next datagram", n == 5 && memcmp(buf, "third", 5) == 0, "%d", n);
	n = recv(s, buf, sizeof buf, MSG_DONTWAIT);
	check("udp don't wait", n == -1 && errno == EAGAIN, "%d %s", n, strerror(errno));
	n = connect(s, &b, sizeof b);
	n = n == 0 ? write(s, "conn", 4) : -1;
	check("udp connect after bind", n == 4 && read(c, buf, sizeof buf) == 4, "%d %s", n, strerror(errno));
	close(c);
	c = socket(AF_INET, SOCK_DGRAM, 0);
	n = send(c, "x", 1, 0);
	check("udp no peer", n == -1 && errno == EDESTADDRREQ, "%d %s", n, strerror(errno));
	close(c);
	close(s);

	s = socket(AF_INET, SOCK_STREAM, 0);
	v1 = 7;
	len = sizeof v1;
	n = getsockopt(s, SOL_SOCKET, SO_REUSEADDR, &v1, &len);
	check("SO_REUSEADDR unset", n == 0 && v1 == 0, "%d %d", n, v1);
	v1 = 1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &v1, sizeof v1);
	v1 = 0;
	n = getsockopt(s, SOL_SOCKET, SO_REUSEADDR, &v1, &len);
	check("SO_REUSEADDR set", n == 0 && v1 != 0, "%d %d", n, v1);
	len = sizeof b;
	n = getpeername(s, &b, &len);
	check("getpeername: not connected", n == -1 && errno == ENOTCONN, "%d %s", n, strerror(errno));
	a = loop(0);
	bind(s, &a, sizeof a);
	n = listen(s, 5);
	len = sizeof a;
	getsockname(s, &a, &len);
	check("tcp listen", n == 0 && a.sin_port != 0, "%s", strerror(errno));
	c = socket(AF_INET, SOCK_STREAM, 0);
	n = connect(c, &a, sizeof a);
	len = sizeof b;
	i = n == 0 ? accept(s, &b, &len) : -1;
	check("tcp accept", i >= 0 && len == sizeof b, "%s", strerror(errno));
	n = write(c, "abcdef", 6);
	n = recv(i, buf, 3, MSG_PEEK);
	check("tcp peek", n == 3 && recv(i, buf, sizeof buf, 0) == 6, "%d", n);
	write(c, "last", 4);
	n = shutdown(c, SHUT_WR);
	check("shutdown SHUT_WR", n == 0, "%s", strerror(errno));
	n = recv(i, buf, sizeof buf, 0);
	check("the data before it", n == 4, "%d", n);
	n = recv(i, buf, sizeof buf, 0);
	check("the end after it", n == 0, "%d", n);
	n = write(i, "still", 5);
	check("the other way still open", n == 5 && recv(c, buf, 5, MSG_WAITALL) == 5, "%d", n);
	close(i);
	close(c);
	close(s);
	/* listen must not use up atexit's places */
	for(i = 0; i < 40; i++){
		s = socket(AF_INET, SOCK_STREAM, 0);
		b = loop(0);
		if(bind(s, &b, sizeof b) < 0 || listen(s, 5) < 0)
			break;
		close(s);
	}
	check("40 listens, then atexit", i == 40 && atexit(noexit) == 0, "%d", i);
	/* a full connection on this machine: no wait (it went past the queue, tcp's bypass) */
	s = socket(AF_INET, SOCK_STREAM, 0);
	b = loop(0);
	bind(s, &b, sizeof b);
	listen(s, 5);
	len = sizeof b;
	getsockname(s, &b, &len);
	c = socket(AF_INET, SOCK_STREAM, 0);
	connect(c, &b, sizeof b);
	len = sizeof b;
	i = accept(s, &b, &len);
	fcntl(c, F_SETFL, fcntl(c, F_GETFL)|O_NONBLOCK);
	for(len = 0; len < 100000 && (n = write(c, big, sizeof big)) > 0; len++)
		;
	check("tcp full: EAGAIN", n == -1 && errno == EAGAIN, "%d after %d", n, len);
	p.fd = c;
	p.events = POLLOUT;
	check("tcp full: poll", poll(&p, 1, 50) == 0, "%x", p.revents);
	close(c);
	close(i);
	close(s);
	s = socket(AF_INET, SOCK_STREAM, 0);
	n = listen(s, 5);
	len = sizeof b;
	getsockname(s, &b, &len);
	check("listen without bind", n == 0 && b.sin_port != 0, "%d", n);
	close(s);
	{	/* a Unix socket's server and client in one thread, without O_NONBLOCK and with it */
		struct sockaddr_un un;
		int k;

		memset(&un, 0, sizeof un);
		un.sun_family = AF_UNIX;
		strcpy(un.sun_path, "/tmp/apegnu.sock");
		unlink(un.sun_path);
		s = socket(AF_UNIX, SOCK_STREAM, 0);
		bind(s, &un, sizeof un);
		listen(s, 5);
		for(k = 0; k < 2; k++){
			c = socket(AF_UNIX, k ? SOCK_STREAM|SOCK_NONBLOCK : SOCK_STREAM, 0);
			n = connect(c, &un, sizeof un);
			i = write(c, "early", 5);
			len = accept(s, NULL, NULL);
			memset(big, 0, 16);
			check("unix: connect before accept", n == 0 && i == 5 && read(len, big, 16) == 5 && memcmp(big, "early", 5) == 0, "%d %d", n, i);
			write(len, "answer", 6);
			p.fd = c;
			p.events = POLLIN;
			poll(&p, 1, 1000);
			n = read(c, big, 16);
			check("unix: the server's data alone", n == 6 && memcmp(big, "answer", 6) == 0, "%d", n);
			close(c);
			close(len);
		}
		/* two clients that write and are gone before the accept */
		for(k = 0; k < 2; k++){
			c = socket(AF_UNIX, SOCK_STREAM, 0);
			connect(c, &un, sizeof un);
			write(c, k ? "two" : "one", 3);
			close(c);
		}
		for(k = 0; k < 2; k++){
			len = accept(s, NULL, NULL);
			n = read(len, big, 16);
			i = read(len, big+16, 16);
			check("unix: a client gone before accept", len >= 0 && n == 3 && memcmp(big, k ? "two" : "one", 3) == 0 && i == 0, "%d %d", n, i);
			close(len);
		}
		close(s);
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		n = connect(c, &un, sizeof un);
		check("unix: listener closed: ECONNREFUSED", n == -1 && errno == ECONNREFUSED, "%d %d", n, errno);
		close(c);
		s = socket(AF_UNIX, SOCK_STREAM, 0);
		check("unix: its name is free again", bind(s, &un, sizeof un) == 0, "%d", errno);
		close(s);
		unlink(un.sun_path);
	}
	{	/* a listener passed over exec: it lives on when the parent closes its own */
		struct sockaddr_un u2;
		char num[16], got[8];
		int k;
		char *av[] = { helper(tc), "-accept", num, NULL };

		memset(&u2, 0, sizeof u2);
		u2.sun_family = AF_UNIX;
		strcpy(u2.sun_path, "/tmp/apegnutest.exec");
		unlink(u2.sun_path);
		s = socket(AF_UNIX, SOCK_STREAM, 0);
		bind(s, (struct sockaddr *)&u2, sizeof u2);
		listen(s, 5);
		sprintf(num, "%d", s);
		if((k = fork()) == 0){
			execv(av[0], av);
			_exit(1);
		}
		usleep(300000);
		close(s);
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		n = connect(c, (struct sockaddr *)&u2, sizeof u2);
		memset(got, 0, sizeof got);
		if(n == 0)
			read(c, got, 5);
		check("unix: a listener passed over exec", n == 0 && strcmp(got, "hello") == 0, "%d %s", n, got);
		close(c);
		waitpid(k, NULL, 0);
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		n = connect(c, (struct sockaddr *)&u2, sizeof u2);
		check("unix: and gone with its last process", n == -1, "%d", n);
		close(c);
		unlink(u2.sun_path);
	}
	{	/* a tcp listener over SCM_RIGHTS: a socket for the one who gets it */
		int sv2[2], k, got = -1;
		char cbuf[CMSG_SPACE(sizeof(int))], t[4];
		struct msghdr mh;
		struct iovec io = { "m", 1 };
		struct cmsghdr *h;

		memset(&b, 0, sizeof b);
		b.sin_family = AF_INET;
		b.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		s = socket(AF_INET, SOCK_STREAM, 0);
		bind(s, (struct sockaddr *)&b, sizeof b);
		listen(s, 5);
		len = sizeof b;
		getsockname(s, (struct sockaddr *)&b, &len);
		socketpair(AF_UNIX, SOCK_STREAM, 0, sv2);
		memset(&mh, 0, sizeof mh);
		memset(cbuf, 0, sizeof cbuf);
		mh.msg_iov = &io;
		mh.msg_iovlen = 1;
		mh.msg_control = cbuf;
		mh.msg_controllen = sizeof cbuf;
		if((k = fork()) == 0){
			close(s);
			close(sv2[0]);
			io.iov_base = t;
			if(recvmsg(sv2[1], &mh, 0) == 1 && (h = CMSG_FIRSTHDR(&mh)) != NULL){
				memcpy(&got, CMSG_DATA(h), sizeof got);
				if((c = accept(got, NULL, NULL)) >= 0)
					write(c, "yes", 3);
			}
			_exit(0);
		}
		close(sv2[1]);
		h = CMSG_FIRSTHDR(&mh);
		h->cmsg_level = SOL_SOCKET;
		h->cmsg_type = SCM_RIGHTS;
		h->cmsg_len = CMSG_LEN(sizeof(int));
		memcpy(CMSG_DATA(h), &s, sizeof(int));
		n = sendmsg(sv2[0], &mh, 0);
		c = socket(AF_INET, SOCK_STREAM, 0);
		connect(c, (struct sockaddr *)&b, sizeof b);
		p.fd = c;
		p.events = POLLIN;
		memset(t, 0, sizeof t);
		if(poll(&p, 1, 3000) == 1)
			read(c, t, 3);
		check("a tcp listener over SCM_RIGHTS", n == 1 && strcmp(t, "yes") == 0, "%d %s", n, t);
		if(t[0] == 0)
			kill(k, SIGKILL);
		waitpid(k, NULL, 0);
		close(c);
		close(s);
		close(sv2[0]);
	}
	{
		int r1, e1, r2, e2;

		n = open("/tmp/rmdir.file", O_CREAT|O_WRONLY, 0600);
		close(n);
		errno = 0;
		r1 = rmdir("/tmp/rmdir.file");
		e1 = errno;
		r2 = access("/tmp/rmdir.file", F_OK);
		check("rmdir leaves a file", r1 < 0 && e1 == ENOTDIR && r2 == 0, "%d errno %d there %d", r1, e1, r2);
		unlink("/tmp/rmdir.file");
		mkdir("/tmp/rmdir.dir", 0700);
		r1 = rmdir("/tmp/rmdir.dir");
		r2 = open("/tmp/rmdir.none/", O_CREAT|O_WRONLY, 0600);
		e2 = errno;
		check("rmdir; open of name/", r1 == 0 && r2 < 0 && e2 == EISDIR, "%d; %d errno %d", r1, r2, e2);
	}
	{	/* once a listener is closed nobody connects to it, and its port is free */
		struct sockaddr_in in;
		socklen_t len;
		int k, l, c, conn = 0, bound = 0;

		for(k = 0; k < 50; k++){
			memset(&in, 0, sizeof in);
			in.sin_family = AF_INET;
			in.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			l = socket(AF_INET, SOCK_STREAM, 0);
			bind(l, (struct sockaddr*)&in, sizeof in);
			listen(l, 5);
			len = sizeof in;
			getsockname(l, (struct sockaddr*)&in, &len);
			close(l);
			c = socket(AF_INET, SOCK_STREAM, 0);
			if(connect(c, (struct sockaddr*)&in, sizeof in) < 0 && errno == ECONNREFUSED)
				conn++;
			close(c);
			l = socket(AF_INET, SOCK_STREAM, 0);
			if(bind(l, (struct sockaddr*)&in, sizeof in) == 0 && listen(l, 5) == 0)
				bound++;
			close(l);
		}
		check("closed listener: refused, port free", conn == 50 && bound == 50, "of 50: %d refused, %d bound again", conn, bound);
	}
	{	/* a process group has its leader's number */
		pid_t k, g;
		int e = 0, p2[2], got = 0, r1, r2;
		char t[8];

		pipe(p2);
		if((k = fork()) == 0){
			if(setsid() != getpid() || getpgrp() != getpid())
				_exit(1);
			fork();
			write(p2[1], "x", 1);
			for(;;)
				sleep(10);
		}
		close(p2[1]);
		while(got < 2 && read(p2[0], t, 1) == 1)
			got++;
		g = getpgid(k);
		r1 = killpg(k, SIGKILL);
		waitpid(k, &e, 0);
		r2 = read(p2[0], t, 1);		/* the end: its child is gone too */
		close(p2[0]);
		check("killpg", g == k && getpgid(0) == getpgrp() && r1 == 0 && WIFSIGNALED(e) && WTERMSIG(e) == SIGKILL && r2 == 0, "pid %d group %d, %d, status %#x, %d", k, g, r1, e, r2);
		/* the child closes its files before it leaves the group */
		for(e = 0; e < 200; e++){
			errno = 0;
			if((r1 = killpg(k, SIGTERM)) < 0)
				break;
			usleep(10000);
		}
		check("killpg: nobody", r1 < 0 && errno == ESRCH, "%d errno %d", r1, errno);
		if((k = fork()) == 0){
			setpgid(0, 0);
			kill(0, SIGTERM);
			sleep(2);
			_exit(0);
		}
		waitpid(k, &e, 0);
		check("kill(0) reaches its caller", WIFSIGNALED(e) && WTERMSIG(e) == SIGTERM, "status %#x", e);
	}
	{	/* descriptors come through whatever signals the receiver gets */
		int sv2[2], k, m, got, lost = 0;
		char cbuf[CMSG_SPACE(sizeof(int))], t[4];
		struct msghdr mh;
		struct iovec io = { t, 1 };
		struct cmsghdr *h;
		pid_t me = getpid(), killer;

		signal(SIGUSR1, noexit1);
		socketpair(AF_UNIX, SOCK_STREAM, 0, sv2);
		if((k = fork()) == 0){
			for(i = 0; i < 300; i++){
				memset(&mh, 0, sizeof mh);
				memset(cbuf, 0, sizeof cbuf);
				mh.msg_iov = &io;
				mh.msg_iovlen = 1;
				mh.msg_control = cbuf;
				mh.msg_controllen = sizeof cbuf;
				h = CMSG_FIRSTHDR(&mh);
				h->cmsg_level = SOL_SOCKET;
				h->cmsg_type = SCM_RIGHTS;
				h->cmsg_len = CMSG_LEN(sizeof(int));
				memcpy(CMSG_DATA(h), &sv2[1], sizeof(int));
				sendmsg(sv2[1], &mh, 0);
			}
			_exit(0);
		}
		if((killer = fork()) == 0)
			for(;;){
				kill(me, SIGUSR1);
				usleep(100);
			}
		for(m = 0; m < 300; ){
			memset(&mh, 0, sizeof mh);
			mh.msg_iov = &io;
			mh.msg_iovlen = 1;
			mh.msg_control = cbuf;
			mh.msg_controllen = sizeof cbuf;
			p.fd = sv2[0];
			p.events = POLLIN;
			n = poll(&p, 1, 3000);
			if(n < 0 && errno == EINTR)
				continue;
			if(n != 1)
				break;
			n = recvmsg(sv2[0], &mh, 0);
			if(n < 0 && errno == EINTR)
				continue;
			if(n != 1)
				break;
			m++;
			if((h = CMSG_FIRSTHDR(&mh)) == NULL || mh.msg_controllen == 0)
				lost++;
			else{
				memcpy(&got, CMSG_DATA(h), sizeof got);
				close(got);
			}
		}
		kill(killer, SIGKILL);
		while(waitpid(killer, NULL, 0) < 0 && errno == EINTR)
			;
		while(waitpid(k, NULL, 0) < 0 && errno == EINTR)
			;
		signal(SIGUSR1, SIG_DFL);
		check("descriptors under signals", m == 300 && lost == 0, "%d came, %d without", m, lost);
		close(sv2[0]);
		close(sv2[1]);
	}
	{	/* a server that ends without an accept: its clients see the end */
		struct sockaddr_un u3;
		int k, st;
		char t;

		memset(&u3, 0, sizeof u3);
		u3.sun_family = AF_UNIX;
		strcpy(u3.sun_path, "/tmp/apegnutest.exit");
		unlink(u3.sun_path);
		if((k = fork()) == 0){
			s = socket(AF_UNIX, SOCK_STREAM, 0);
			bind(s, (struct sockaddr *)&u3, sizeof u3);
			listen(s, 5);
			usleep(500000);
			_exit(0);
		}
		usleep(200000);
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		st = connect(c, (struct sockaddr *)&u3, sizeof u3);
		p.fd = c;
		p.events = POLLIN;
		n = poll(&p, 1, 3000);
		check("unix: the server ends without accept", st == 0 && n == 1 && read(c, &t, 1) <= 0, "%d %d", st, n);
		close(c);
		waitpid(k, NULL, 0);
		unlink(u3.sun_path);
	}
	{	/* 60 calls before the first accept, none lost though it comes late */
		int cv[60], k, up, got;
		char t;

		memset(&b, 0, sizeof b);
		b.sin_family = AF_INET;
		b.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		s = socket(AF_INET, SOCK_STREAM, 0);
		bind(s, (struct sockaddr *)&b, sizeof b);
		listen(s, 100);
		len = sizeof b;
		getsockname(s, (struct sockaddr *)&b, &len);
		for(k = up = 0; k < 60; k++){
			cv[k] = socket(AF_INET, SOCK_STREAM, 0);
			if(connect(cv[k], (struct sockaddr *)&b, sizeof b) == 0)
				up++;
		}
		sleep(4);	/* as long as the kernel keeps a call it has no room for */
		for(k = 0; k < 60; k++){
			p.fd = s;
			p.events = POLLIN;
			if(poll(&p, 1, 2000) != 1 || (c = accept(s, NULL, NULL)) < 0)
				break;
			write(c, "x", 1);
			close(c);
		}
		for(i = got = 0; i < 60; i++){
			p.fd = cv[i];
			p.events = POLLIN;
			if(k == 60 && poll(&p, 1, 2000) == 1 && read(cv[i], &t, 1) == 1 && t == 'x')
				got++;
			close(cv[i]);
		}
		close(s);
		check("60 tcp calls before accept", up == 60 && k == 60 && got == 60, "%d %d %d", up, k, got);
	}
	/* O_NONBLOCK set before listen: accept does not wait; a write after the other's close */
	s = socket(AF_INET, SOCK_STREAM, 0);
	fcntl(s, F_SETFL, O_NONBLOCK);
	b = loop(0);
	bind(s, &b, sizeof b);
	listen(s, 5);
	len = sizeof b;
	n = accept(s, &b, &len);
	check("accept: EAGAIN", n == -1 && errno == EAGAIN, "%d %d", n, errno);
	len = sizeof b;
	getsockname(s, &b, &len);
	fcntl(s, F_SETFL, 0);
	c = socket(AF_INET, SOCK_STREAM, 0);
	connect(c, &b, sizeof b);
	len = sizeof b;
	i = accept(s, &b, &len);
	close(i);
	usleep(20000);
	n = send(c, "x", 1, MSG_NOSIGNAL);
	i = send(c, "x", 1, MSG_NOSIGNAL);
	check("send after the other's close: one goes, then EPIPE", n == 1 && i == -1 && errno == EPIPE, "%d %d", n, i);
	close(c);
	close(s);
	/* the port is free again */
	for(i = 0; i < 50; i++){
		s = socket(AF_INET, SOCK_STREAM, 0);
		if((n = bind(s, &a, sizeof a)) == 0 && (n = listen(s, 5)) == 0)
			break;
		close(s);
		usleep(20000);
	}
	check("the port again after close", n == 0, "%s", strerror(errno));
	close(s);

	socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
	memset(&m, 0, sizeof m);
	memset(big, 'b', sizeof big);
	v[0].iov_base = "head";
	v[0].iov_len = 4;
	v[1].iov_base = big;
	v[1].iov_len = 2000;
	m.msg_iov = v;
	m.msg_iovlen = 2;
	n = sendmsg(sv[0], &m, 0);
	check("sendmsg without descriptors", n == 2004, "%d", n);
	n = recv(sv[1], big, sizeof big, 0);
	check("its data by recv", n == 2004 && memcmp(big, "headb", 5) == 0, "%d", n);
	write(sv[0], big, 2004);
	v[0].iov_base = big;
	v[0].iov_len = sizeof big;
	m.msg_iovlen = 1;
	n = recvmsg(sv[1], &m, 0);
	check("recvmsg of written data", n == 2004, "%d", n);
	{	/* data, a message with a descriptor, data: kept apart (Wayland's clients) */
		char ctl[CMSG_SPACE(sizeof(int))];
		struct cmsghdr *h;
		int got;

		write(sv[0], "plain", 5);
		v[0].iov_base = "withfd";
		v[0].iov_len = 6;
		m.msg_control = ctl;
		m.msg_controllen = sizeof ctl;
		h = CMSG_FIRSTHDR(&m);
		h->cmsg_level = SOL_SOCKET;
		h->cmsg_type = SCM_RIGHTS;
		h->cmsg_len = CMSG_LEN(sizeof(int));
		memcpy(CMSG_DATA(h), &sv[0], sizeof(int));
		sendmsg(sv[0], &m, 0);
		write(sv[0], "tail", 4);
		p.fd = sv[1];
		p.events = POLLIN;
		poll(&p, 1, 1000);
		usleep(50000);
		v[0].iov_base = big;
		v[0].iov_len = sizeof big;
		m.msg_controllen = sizeof ctl;
		n = recvmsg(sv[1], &m, 0);
		check("data before a message with a descriptor", n == 5 && m.msg_controllen == 0, "%d %d", n, (int)m.msg_controllen);
		m.msg_controllen = sizeof ctl;
		n = recvmsg(sv[1], &m, 0);
		got = m.msg_controllen > 0;
		if(got){
			memcpy(&i, CMSG_DATA(CMSG_FIRSTHDR(&m)), sizeof(int));
			close(i);
		}
		check("the message", n == 6 && got && memcmp(big, "withfd", 6) == 0, "%d %d", n, got);
		m.msg_controllen = sizeof ctl;
		n = recvmsg(sv[1], &m, 0);
		check("data after it", n == 4 && memcmp(big, "tail", 4) == 0, "%d", n);
	}
	{	/* a child polls and leaves the data to the parent */
		int pv[2], pw[2];
		char t[8];

		pipe(pv);
		pipe(pw);
		if((n = fork()) == 0){
			p.fd = pv[0];
			p.events = POLLIN;
			poll(&p, 1, 1);
			write(pv[1], "one", 3);
			n = poll(&p, 1, 1000);
			write(pw[1], n == 1 ? "y" : "n", 1);
			poll(&p, 1, 0);
			usleep(50000);
			_exit(0);
		}
		read(pw[0], t, 1);
		waitpid(n, NULL, 0);
		p.fd = pv[0];
		p.events = POLLIN;
		n = poll(&p, 1, 1000);
		memset(t+1, 0, 4);
		if(n == 1)
			read(pv[0], t+1, 4);
		check("poll in a child leaves the parent's data", t[0] == 'y' && n == 1 && memcmp(t+1, "one", 3) == 0, "%c %d", t[0], n);
		n = poll(&p, 1, 20);
		check("poll: the pipe is empty again", n == 0, "%d", n);
		close(pv[0]); close(pv[1]); close(pw[0]); close(pw[1]);
	}
	{	/* the reader's descriptor closed after poll: the writer's error comes at once */
		int pv[2], k;

		for(k = n = 0; k < 20; k++){
			pipe(pv);
			p.fd = pv[0];
			p.events = POLLIN;
			poll(&p, 1, 1);
			close(pv[0]);
			if(send(pv[1], "x", 1, MSG_NOSIGNAL) == -1)
				n++;
			close(pv[1]);
		}
		check("a polled pipe closed: no reader any more", n == 20, "%d", n);
	}
	n = shutdown(sv[0], SHUT_WR);
	check("unix shutdown", n == 0 && read(sv[1], buf, 1) == 0, "%d %s", n, strerror(errno));
	n = write(sv[1], "yet", 3);
	check("unix: the other way still open", n == 3 && read(sv[0], buf, sizeof buf) == 3, "%d", n);
	close(sv[0]);
	close(sv[1]);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, scm);
	ATF_TP_ADD_TC(tp, unixnames);
	ATF_TP_ADD_TC(tp, nosignal);
	ATF_TP_ADD_TC(tp, sockets);
	return atf_no_error();
}
