/* libavl (avl(2)): against an array with the same keys */
#include <u.h>
#include <libc.h>
#include <avl.h>
#include <atf.h>

enum { N = 500 };

typedef struct Node Node;
struct Node
{
	Avl;
	int	key;
	int	val;
};

static Node *have[N];

static int
nodecmp(Avl *a, Avl *b)
{
	return ((Node*)a)->key - ((Node*)b)->key;
}

static Node*
node(int key, int val)
{
	Node *n;

	n = mallocz(sizeof *n, 1);
	REQUIRE(n != nil, "no memory");
	n->key = key;
	n->val = val;
	return n;
}

static Node*
look(Avltree *t, int key, int dir)
{
	Node n;

	memset(&n, 0, sizeof n);
	n.key = key;
	return (Node*)avllookup(t, &n, dir);
}

/* the height, -1 when the balance or a parent is wrong */
static int
height(Avl *a, Avl *p)
{
	int l, r;

	if(a == nil)
		return 0;
	if(a->p != p)
		return -1;
	l = height(a->c[0], a);
	r = height(a->c[1], a);
	if(l < 0 || r < 0 || r-l != a->balance || r-l > 1 || l-r > 1)
		return -1;
	return 1 + (l > r ? l : r);
}

/* the tree has what have has, in both directions */
static int
same(Avltree *t)
{
	Avl *a;
	int i;

	if(height(t->root, nil) < 0)
		return 0;
	a = avlmin(t);
	for(i = 0; i < N; i++)
		if(have[i] != nil){
			if((Node*)a != have[i])
				return 0;
			a = avlnext(a);
		}
	if(a != nil)
		return 0;
	a = avlmax(t);
	for(i = N-1; i >= 0; i--)
		if(have[i] != nil){
			if((Node*)a != have[i])
				return 0;
			a = avlprev(a);
		}
	return a == nil;
}

static void
empty(void)
{
	Avltree *t;

	t = avlcreate(nodecmp);
	REQUIRE(t != nil, "avlcreate: %r");
	CHECK(avlmin(t) == nil, "min of an empty tree");
	CHECK(avlmax(t) == nil, "max of an empty tree");
	CHECK(look(t, 1, 0) == nil && look(t, 1, 1) == nil && look(t, 1, -1) == nil, "found in an empty tree");
	have[3] = node(3, 0);
	CHECK(avldelete(t, have[3]) == nil, "deleted from an empty tree");
	CHECK(avlinsert(t, have[3]) == nil, "insert");
	CHECK(same(t), "one node");
	CHECK((Node*)avldelete(t, have[3]) == have[3], "delete");
	have[3] = nil;
	CHECK(same(t), "empty again");
}

static void
random(void)
{
	Avltree t;
	Node *n, k;
	Avl *old;
	int i, j, bad;

	avlinit(&t, nodecmp);
	srand(1);
	bad = 0;
	memset(&k, 0, sizeof k);
	for(i = 0; i < 20000; i++){
		j = nrand(N);
		if(nrand(100) < (i/4000&1 ? 30 : 70)){
			n = node(j, i);
			old = avlinsert(&t, n);
			if((Node*)old != have[j])
				bad++;
			free(old);
			have[j] = n;
		}else{
			k.key = j;
			old = avldelete(&t, &k);
			if((Node*)old != have[j])
				bad++;
			free(old);
			have[j] = nil;
		}
		if(i%50 == 0 && !same(&t))
			bad++;
	}
	CHECK(bad == 0, "%d steps went wrong", bad);
	CHECK(same(&t), "the end");
	for(i = 0; i < N; i++){
		k.key = i;
		avldelete(&t, &k);
	}
	CHECK(t.root == nil, "nodes are left");
}

static void
order(void)
{
	Avltree *t;
	int i, h;

	t = avlcreate(nodecmp);
	for(i = 0; i < N; i++)
		avlinsert(t, have[i] = node(i, i));
	CHECK(same(t), "ascending");
	h = height(t->root, nil);
	CHECK(h == 9, "height %d of 500 nodes put in ascending", h);
	for(i = 0; i < N; i += 2){
		avldelete(t, have[i]);
		have[i] = nil;
	}
	CHECK(same(t), "each second deleted");
}

static void
nearest(void)
{
	Avltree *t;
	Node *n;
	int i, bad;

	t = avlcreate(nodecmp);
	for(i = 10; i < 200; i += 10)
		avlinsert(t, node(i, i));
	bad = 0;
	for(i = 1; i < 210; i++){
		n = look(t, i, 0);
		if((n != nil) != (i%10 == 0 && i < 200) || n != nil && n->key != i)
			bad++;
		n = look(t, i, -1);
		if(i < 10 ? n != nil : n == nil || n->key != (i >= 190 ? 190 : i/10*10))
			bad++;
		n = look(t, i, 1);
		if(i > 190 ? n != nil : n == nil || n->key != (i+9)/10*10)
			bad++;
	}
	CHECK(bad == 0, "%d of 627 lookups wrong", bad);
}

static Atfcase cases[] = {
	{"empty", "an empty tree, one node", empty},
	{"random", "20000 inserts and deletes", random, 120},
	{"order", "keys in order, the height", order},
	{"nearest", "avllookup's direction", nearest},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
