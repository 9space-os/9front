/* libgeometry (geometry(2)) */
#include <u.h>
#include <libc.h>
#include <geometry.h>
#include <atf.h>

static int
near(double a, double b)
{
	return fabs(a-b) < 1e-9;
}

static int
eq2(Point2 p, double x, double y, double w)
{
	return near(p.x, x) && near(p.y, y) && near(p.w, w);
}

static int
eq3(Point3 p, double x, double y, double z, double w)
{
	return near(p.x, x) && near(p.y, y) && near(p.z, z) && near(p.w, w);
}

#define IS2(p, X, Y, W)	do{ Point2 q_; q_ = p; CHECK(eq2(q_, X, Y, W), "%g %g %g", q_.x, q_.y, q_.w); }while(0)
#define IS3(p, X, Y, Z, W)	do{ Point3 q_; q_ = p; CHECK(eq3(q_, X, Y, Z, W), "%g %g %g %g", q_.x, q_.y, q_.z, q_.w); }while(0)

static void
points(void)
{
	Point2 t[4];
	Point3 s[2], b;

	IS2(addpt2(Pt2(1,2,1), Vec2(3,4)), 4, 6, 1);
	IS2(subpt2(Pt2(1,2,1), Pt2(3,5,1)), -2, -3, 0);
	IS2(mulpt2(Vec2(1,2), 3), 3, 6, 0);
	IS2(divpt2(Vec2(3,6), 3), 1, 2, 0);
	IS2(lerp2(Pt2(0,0,1), Pt2(10,20,1), 0.25), 2.5, 5, 1);
	CHECK(near(dotvec2(Vec2(1,2), Vec2(3,4)), 11), "dotvec2");
	CHECK(near(vec2len(Vec2(3,4)), 5), "vec2len");
	IS2(normvec2(Vec2(3,4)), 0.6, 0.8, 0);
	IS2(normvec2(Vec2(0,0)), 0, 0, 0);
	t[0] = Pt2(0,0,1); t[1] = Pt2(4,0,1); t[2] = Pt2(4,4,1); t[3] = Pt2(0,4,1);
	IS2(centroid(t, 4), 2, 2, 1);
	CHECK(ptinpoly(Pt2(1,1,1), t, 4) == 1, "a point in the square");
	CHECK(ptinpoly(Pt2(5,1,1), t, 4) == 0, "a point beside it");
	b = barycoords(t[0], t[1], t[2], Pt2(3,1,1));
	CHECK(near(b.x+b.y+b.z, 1), "the coordinates' sum: %g", b.x+b.y+b.z);
	IS2(berp2(t[0], t[1], t[2], b), 3, 1, 1);
	CHECK(edgeptcmp(t[0], t[1], Pt2(1,-1,1)) > 0, "right of the edge");
	CHECK(edgeptcmp(t[0], t[1], Pt2(1,1,1)) < 0, "left of it");
	CHECK(edgeptcmp(t[0], t[1], Pt2(2,0,1)) == 0, "on it");

	IS3(addpt3(Pt3(1,2,3,1), Vec3(1,1,1)), 2, 3, 4, 1);
	IS3(subpt3(Pt3(1,2,3,1), Pt3(1,1,1,1)), 0, 1, 2, 0);
	IS3(mulpt3(Vec3(1,2,3), 2), 2, 4, 6, 0);
	IS3(divpt3(Vec3(2,4,6), 2), 1, 2, 3, 0);
	IS3(lerp3(Pt3(0,0,0,1), Pt3(2,4,6,1), 0.5), 1, 2, 3, 1);
	CHECK(near(dotvec3(Vec3(1,2,3), Vec3(4,5,6)), 32), "dotvec3");
	IS3(crossvec3(Vec3(1,0,0), Vec3(0,1,0)), 0, 0, 1, 0);
	IS3(crossvec3(Vec3(1,2,3), Vec3(4,5,6)), -3, 6, -3, 0);
	CHECK(near(vec3len(Vec3(2,3,6)), 7), "vec3len");
	IS3(normvec3(Vec3(0,0,5)), 0, 0, 1, 0);
	s[0] = Pt3(0,0,0,1); s[1] = Pt3(2,4,6,1);
	IS3(centroid3(s, 2), 1, 2, 3, 1);
	CHECK(near(flerp(1, 3, 0.5), 2) && near(fclamp(5, 0, 2), 2) && near(fclamp(-5, 0, 2), 0) && near(fclamp(1, 0, 2), 1), "flerp, fclamp");
	CHECK(near(fberp(1, 2, 3, Vec3(0.5, 0.25, 0.25)), 1.75), "fberp");
}

static void
solids(void)
{
	Point3 r[2], c;

	c = Pt3(0,0,0,1);
	CHECK(lineXsphere(r, Pt3(-5,0,0,1), Pt3(5,0,0,1), c, 1, 0) == 2, "a line through the ball");
	CHECK(near(fabs(r[0].x), 1) && near(r[0].x, -r[1].x) && near(r[0].y, 0), "at %g and %g", r[0].x, r[1].x);
	CHECK(lineXsphere(r, Pt3(-5,1,0,1), Pt3(5,1,0,1), c, 1, 0) == 1, "a line that touches it");
	CHECK(lineXsphere(r, Pt3(-5,2,0,1), Pt3(5,2,0,1), c, 1, 0) == 0, "a line beside it");
	CHECK(lineXsphere(nil, Pt3(2,0,0,1), Pt3(5,0,0,1), c, 1, 1) == 0, "a ray away from it");
	CHECK(lineXsphere(nil, Pt3(-5,0,0,1), Pt3(5,0,0,1), c, 1, 1) == 2, "a ray to it");
	CHECK(ptincylinder(Pt3(0,0.5,1,1), c, Pt3(0,0,2,1), 1) == 1, "in the cylinder");
	CHECK(ptincylinder(Pt3(0,1.5,1,1), c, Pt3(0,0,2,1), 1) == 0, "beside it");
	CHECK(ptincylinder(Pt3(0,0,3,1), c, Pt3(0,0,2,1), 1) == 0, "over it");
	CHECK(ptincone(Pt3(0,0.4,1,1), c, Pt3(0,0,2,1), 1) == 1, "in the cone");
	CHECK(ptincone(Pt3(0,0.6,1,1), c, Pt3(0,0,2,1), 1) == 0, "beside it");
}

static void
matrices(void)
{
	Matrix a = {2, 0, 1,  1, 3, 2,  1, 1, 1}, b, i;
	Matrix3 c = {1, 2, 0, 1,  0, 1, 3, 0,  2, 0, 1, 1,  1, 1, 0, 2}, d, e;
	int x, y, bad;

	CHECK(near(detm(a), 0), "det of a: %g", detm(a));
	a[0][0] = 4;
	CHECK(near(detm(a), 2), "det of a: %g", detm(a));
	CHECK(near(tracem(a), 8), "trace: %g", tracem(a));
	CHECK(near(minorm(a, 0, 1), -1) && near(cofactorm(a, 0, 1), 1), "minor %g, cofactor %g", minorm(a, 0, 1), cofactorm(a, 0, 1));
	memmove(b, a, sizeof b);
	invm(b);
	mulm(b, a);
	identity(i);
	bad = 0;
	for(x = 0; x < 3; x++)
		for(y = 0; y < 3; y++)
			if(!near(b[x][y], i[x][y]) || i[x][y] != (x == y))
				bad++;
	CHECK(bad == 0, "the inverse times a: %d elements", bad);
	memmove(b, a, sizeof b);
	transposem(b);
	CHECK(b[0][1] == a[1][0] && b[2][0] == a[0][2] && b[1][1] == a[1][1], "transposem");
	addm(b, a);
	subm(b, a);
	smulm(b, 2);
	CHECK(near(b[0][1], 2*a[1][0]), "addm, subm, smulm");
	b[0][0] = 1; b[0][1] = 0; b[0][2] = 5;
	b[1][0] = 0; b[1][1] = 2; b[1][2] = 6;
	b[2][0] = 0; b[2][1] = 0; b[2][2] = 1;
	IS2(xform(Pt2(1,1,1), b), 6, 8, 1);
	IS2(xform(Vec2(1,1), b), 1, 2, 0);

	CHECK(near(detm3(c), 16), "det of c: %g", detm3(c));
	CHECK(near(tracem3(c), 5), "trace: %g", tracem3(c));
	memmove(d, c, sizeof d);
	invm3(d);
	mulm3(d, c);
	identity3(e);
	for(x = 0; x < 4; x++)
		for(y = 0; y < 4; y++)
			if(!near(d[x][y], e[x][y]) || e[x][y] != (x == y))
				bad++;
	CHECK(bad == 0, "the inverse times c: %d elements", bad);
	memmove(d, c, sizeof d);
	transposem3(d);
	transposem3(d);
	CHECK(memcmp(d, c, sizeof d) == 0, "transposed twice");
	IS3(xform3(Pt3(1,2,3,1), c), 6, 11, 6, 5);
}

static void
quaternions(void)
{
	Quaternion q, r;

	q = mulq(Quat(0,1,0,0), Quat(0,0,1,0));
	CHECK(near(q.r, 0) && near(q.i, 0) && near(q.j, 0) && near(q.k, 1), "i times j");
	q = Quat(1,2,3,4);
	CHECK(near(dotq(q, q), 30) && near(qlen(q), sqrt(30)), "dotq, qlen");
	r = mulq(q, invq(q));
	CHECK(near(r.r, 1) && near(r.i, 0) && near(r.j, 0) && near(r.k, 0), "times the inverse: %g %g %g %g", r.r, r.i, r.j, r.k);
	CHECK(near(qlen(normq(q)), 1), "normq");
	r = subq(addq(q, Quatvec(1, Vec3(1,1,1))), sdivq(smulq(q, 4), 2));
	CHECK(near(r.r, 0) && near(r.i, -1) && near(r.j, -2) && near(r.k, -3), "addq, subq, smulq, sdivq");
	IS3(qrotate(Vec3(1,0,0), Vec3(0,0,1), 90*DEG), 0, 1, 0, 0);
	IS3(qrotate(Vec3(0,1,0), Vec3(1,0,0), 90*DEG), 0, 0, 1, 0);
	r = slerp(Quat(1,0,0,0), Quat(cos(45*DEG),0,0,sin(45*DEG)), 0.5);
	CHECK(near(r.r, cos(22.5*DEG)) && near(r.k, sin(22.5*DEG)), "slerp: %g %g", r.r, r.k);
}

static void
frames(void)
{
	RFrame f;
	RFrame3 g;
	Point2 p;
	Point3 q;

	f.p = Pt2(10,20,1);
	f.bx = Vec2(0,1);
	f.by = Vec2(-1,0);
	IS2(rframexform(Pt2(10,21,1), f), 1, 0, 1);
	p = invrframexform(rframexform(Pt2(3,4,1), f), f);
	IS2(p, 3, 4, 1);
	g.p = Pt3(1,2,3,1);
	g.bx = Vec3(0,1,0);
	g.by = Vec3(0,0,1);
	g.bz = Vec3(1,0,0);
	IS3(rframexform3(Pt3(1,3,3,1), g), 1, 0, 0, 1);
	q = invrframexform3(rframexform3(Pt3(7,8,9,1), g), g);
	IS3(q, 7, 8, 9, 1);
}

static Atfcase cases[] = {
	{"points", "Point2, Point3", points},
	{"solids", "sphere, cylinder, cone", solids},
	{"matrices", "det, inverse, xform", matrices},
	{"quaternions", "products, rotation", quaternions},
	{"frames", "frames of reference", frames},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
