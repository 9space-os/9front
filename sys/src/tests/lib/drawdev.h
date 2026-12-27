/* a display without a screen: drawfs(4) in a name space of the case's own */
static void
nodraw(Display *d, char *s)
{
	USED(d);
	atffail("draw: %s", s);
}

static void
opendraw(void)
{
	Waitmsg *w;
	int pid;

	rfork(RFNAMEG);
	pid = fork();
	if(pid == 0){
		execl("/bin/drawfs", "drawfs", "-r", "400", "300", nil);
		_exits("exec");
	}
	/* it returns once it is mounted */
	while((w = wait()) != nil && w->pid != pid)
		free(w);
	REQUIRE(w != nil && w->msg[0] == 0, "drawfs: %s", w != nil ? w->msg : "?");
	REQUIRE(initdraw(nodraw, nil, "test") >= 0, "initdraw: %r");
}

static uchar*
pixels(Image *i, Rectangle r, int *n)
{
	uchar *b;
	int m;

	flushimage(display, 1);
	m = bytesperline(r, i->depth)*Dy(r);
	b = malloc(m);
	REQUIRE(b != nil && unloadimage(i, r, b, m) == m, "unloadimage: %r");
	*n = m;
	return b;
}
