/*
 *  G-code, the moves of 3D printers and of milling machines - see mesh_reader.h.
 *  C library only.
 *
 *  What a printer lays down becomes a thread of its width and height, in the
 *  colours that slicers give to walls, infill, supports... Without any plastic, the
 *  file is for another machine, and its working moves are drawn as wires.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "mesh_reader.h"

#define MOST_SEGMENTS 1000000 /* above, the threads are made simpler */
#define LAST_SEGMENTS 4000000
#define MAX_POINTS 256
#define PI 3.14159265358979

/* What a thread is for: the names of Cura, PrusaSlicer, OrcaSlicer, Bambu Studio */
enum { INNER_WALL, OUTER_WALL, INFILL, SOLID, TOP, BRIDGE, SUPPORT, SKIRT, OTHER, NB_KINDS, START = NB_KINDS };
static const unsigned char colors[NB_KINDS][3] = {
	{250, 214, 90}, {255, 128, 44}, {186, 62, 52}, {164, 92, 206}, {240, 72, 72}, {90, 140, 200}, {70, 176, 90}, {60, 134, 112}, {230, 150, 70}};

typedef struct
{
	double x, y, z;
} Point;

typedef struct
{
	Mesh *m;
	int print;          /* whether plastic is what is drawn */
	double tolerance;
	int no_infill;
	int start;          /* what the printer does before the object is drawn too */
	size_t segments;
	double lo[3], hi[3]; /* of what is drawn */

	/* the thread being laid: points of the same width, height and kind */
	Point way[MAX_POINTS];
	int ways;
	Point skipped[64];
	int nb_skipped;
	double width, height;
	int kind;
} Drawing;

static int thread_end(Drawing *d);

static void widen(Drawing *d, const Point *p)
{
	const double v[3] = {p->x, p->y, p->z};
	int i;
	for (i = 0; i < 3; i++)
	{
		if (v[i] < d->lo[i])
			d->lo[i] = v[i];
		if (v[i] > d->hi[i])
			d->hi[i] = v[i];
	}
}

static double off_line(const Point *a, const Point *b, const Point *p)
{
	double dx = b->x - a->x, dy = b->y - a->y, dz = b->z - a->z, l = dx * dx + dy * dy + dz * dz;
	double x = p->x - a->x, y = p->y - a->y, z = p->z - a->z, k = l > 0 ? (x * dx + y * dy + z * dz) / l : 0;
	k = k < 0 ? 0 : k > 1 ? 1 : k;
	x -= k * dx;
	y -= k * dy;
	z -= k * dz;
	return x * x + y * y + z * z;
}

/* The thread goes on to p; places that make no difference are left out. */
static int thread_to(Drawing *d, const Point *p)
{
	const Point *anchor;
	int i, err = MESH_OK;
	if (d->ways < 2)
	{
		d->way[d->ways++] = *p;
		return MESH_OK;
	}
	anchor = &d->way[d->ways - 2];
	for (i = 0; i < d->nb_skipped && off_line(anchor, p, &d->skipped[i]) <= d->tolerance * d->tolerance; i++)
		;
	if (i == d->nb_skipped && i < 64 && off_line(anchor, p, &d->way[d->ways - 1]) <= d->tolerance * d->tolerance)
	{
		d->skipped[d->nb_skipped++] = d->way[d->ways - 1];
		d->way[d->ways - 1] = *p;
		return MESH_OK;
	}
	d->nb_skipped = 0;
	if (d->ways == MAX_POINTS)
	{
		Point last = d->way[d->ways - 1];
		err = thread_end(d);
		d->way[d->ways++] = last;
	}
	d->way[d->ways++] = *p;
	return err;
}

/* Four corners around each point, joined to those of the next one. */
static int thread_end(Drawing *d)
{
	const int n = d->ways;
	const double w = d->width / 2, h = d->height / 2;
	double ax = 1, ay = 0;
	size_t first = d->m->nv, s;
	MeshVertex *v;
	int i, k, err;

	d->ways = d->nb_skipped = 0;
	if (n < 2)
		return MESH_OK;
	d->segments += n - 1;
	if (d->segments > LAST_SEGMENTS)
		return MESH_ERR_MEMORY;
	err = mesh_add_vertices(d->m, (size_t)n * 4, &v);
	if (err != MESH_OK)
		return err;
	for (i = 0; i < n; i++)
	{
		const Point *p = &d->way[i];
		double bx = ax, by = ay, sx, sy, l, miter;
		if (i + 1 < n)
		{
			bx = d->way[i + 1].x - p->x;
			by = d->way[i + 1].y - p->y;
			l = sqrt(bx * bx + by * by);
			if (l > 1e-9)
			{
				bx /= l;
				by /= l;
			}
			else
			{
				bx = ax;
				by = ay;
			}
		}
		if (!i)
		{
			ax = bx;
			ay = by;
		}
		/* across the thread, half way between its two directions */
		sx = ay + by;
		sy = -(ax + bx);
		l = sqrt(sx * sx + sy * sy);
		if (l < 0.2) /* back on its steps */
		{
			sx = by;
			sy = -bx;
			l = 1;
		}
		sx /= l;
		sy /= l;
		miter = sx * by - sy * bx;
		miter = miter > 0.6 ? 1 / miter : 1 / 0.6;
		for (k = 0; k < 4; k++, v++)
		{
			const int side = k == 1 ? 1 : k == 3 ? -1 : 0, up = k == 0 ? 1 : k == 2 ? -1 : 0;
			v->p[0] = (float)(p->x + side * sx * w * miter);
			v->p[1] = (float)(p->y + side * sy * w * miter);
			v->p[2] = (float)(p->z - h + up * h);
			v->n[0] = (float)(side * sx);
			v->n[1] = (float)(side * sy);
			v->n[2] = (float)up;
			memcpy(v->c, colors[d->kind < NB_KINDS ? d->kind : OTHER], 3);
		}
		ax = bx;
		ay = by;
	}
	err = mesh_add_triangle(d->m, first, first + 1, first + 2, 0);
	if (err == MESH_OK)
		err = mesh_add_triangle(d->m, first, first + 2, first + 3, 0);
	for (i = 0; i + 1 < n; i++)
		for (k = 0; k < 4 && err == MESH_OK; k++)
		{
			const size_t a = first + i * 4 + k, b = first + i * 4 + (k + 1) % 4;
			err = mesh_add_triangle(d->m, a, a + 4, b, 0);
			if (err == MESH_OK)
				err = mesh_add_triangle(d->m, b, a + 4, b + 4, 0);
		}
	s = first + (size_t)(n - 1) * 4;
	if (err == MESH_OK)
		err = mesh_add_triangle(d->m, s, s + 2, s + 1, 0);
	if (err == MESH_OK)
		err = mesh_add_triangle(d->m, s, s + 3, s + 2, 0);
	return err;
}

/* Whether the text has this word, in lower case here, whatever its own case */
static int has(const char *s, const char *end, const char *word)
{
	size_t n = strlen(word), i;
	for (; (size_t)(end - s) >= n; s++)
	{
		for (i = 0; i < n; i++)
			if ((s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]) != word[i])
				break;
		if (i == n)
			return 1;
	}
	return 0;
}

static int kind_of(const char *s, const char *end)
{
	static const struct
	{
		const char *word;
		int kind;
	} words[] = {
		/* the first that is found: "support interface", "bridge infill"... */
		{"support", SUPPORT}, {"skirt", SKIRT}, {"brim", SKIRT}, {"raft", SKIRT}, {"prime", SKIRT}, {"wipe", SKIRT}, {"custom", START},
		{"bridge", BRIDGE}, {"overhang", BRIDGE}, {"top", TOP}, {"ironing", TOP}, {"skin", SOLID}, {"solid", SOLID}, {"bottom", SOLID},
		{"wall-outer", OUTER_WALL}, {"outer wall", OUTER_WALL}, {"external perimeter", OUTER_WALL}, {"inner", INNER_WALL}, {"perimeter", INNER_WALL}, {"wall", INNER_WALL},
		{"infill", INFILL}, {"fill", INFILL}};
	size_t i;
	for (i = 0; i < sizeof(words) / sizeof(words[0]); i++)
		if (has(s, end, words[i].word))
			return words[i].kind;
	return OTHER;
}

static int begins(const char *s, const char *end, const char *word)
{
	size_t n = strlen(word);
	return (size_t)(end - s) >= n && !memcmp(s, word, n);
}

static int same(const Point *a, const Point *b)
{
	return a->x == b->x && a->y == b->y && a->z == b->z;
}

/* Goes through the whole file. extruded: whether some plastic comes out of it. */
static int run(Drawing *d, const char *p, const char *end, int *extruded)
{
	Point at = {0, 0, 0}, shift = {0, 0, 0};
	double unit = 1, e_at = 0, layer = 0, below = 0, told_width = 0, told_height = 0, thread = PI * 1.75 * 1.75 / 4;
	int relative = 0, e_relative = 0, move = -1, kind = d->start ? OTHER : START, err = MESH_OK, plane = 17;

	*extruded = 0;
	while (p < end && err == MESH_OK)
	{
		const char *line = p, *stop;
		double value[26], v;
		unsigned int set = 0;
		int code = -1, was = 0, i;

		stop = memchr(p, '\n', (size_t)(end - p));
		if (!stop)
			stop = end;
		p = stop < end ? stop + 1 : end;
		while (line < stop)
		{
			char c = *line;
			if (c == ';')
			{
				const char *t = line + 1;
				while (t < stop && *t == ' ')
					t++;
				if (begins(t, stop, "TYPE:") || begins(t, stop, "FEATURE:"))
					kind = kind_of(t, stop);
				else if (begins(t, stop, "WIDTH:") || begins(t, stop, "LINE_WIDTH:") || begins(t, stop, "HEIGHT:") || begins(t, stop, "LAYER_HEIGHT:"))
				{
					int wide = has(t, stop, "width");
					t = (const char *)memchr(t, ':', (size_t)(stop - t)) + 1;
					if (mesh_number(&t, stop, &v) && v > 0.01 && v < 20)
						*(wide ? &told_width : &told_height) = v;
				}
				break;
			}
			if (c == '(')
			{
				while (line < stop && *line != ')')
					line++;
				line += line < stop;
				continue;
			}
			if (c == '*') /* a checksum */
				break;
			if (c >= 'a' && c <= 'z')
				c -= 32;
			line++;
			if (c < 'A' || c > 'Z')
				continue;
			if (!mesh_number(&line, stop, &v))
			{
				/* G28 X, or the name of a macro: nothing for it */
				if (!was && c != 'G' && c != 'M')
					break;
				continue;
			}
			if (c == 'G' || c == 'M')
			{
				int n = (int)(v >= 0 && v < 10000 ? v : 9999);
				was = 1;
				if (c == 'M')
				{
					if (n == 82 || n == 83)
						e_relative = n == 83;
					else if (n >= 100)
					{
						code = 9999; /* temperatures, messages... not places */
						break;
					}
				}
				else if (n == 90 || n == 91)
				{
					relative = e_relative = n == 91;
				}
				else if (n == 20 || n == 21)
					unit = n == 20 ? 25.4 : 1;
				else if (n >= 17 && n <= 19)
					plane = n;
				else if (n <= 3 || n == 28 || n == 92 || (n >= 80 && n <= 89) || n == 4)
					code = n;
				else if (n > 59 || n == 10 || n == 11 || n == 29)
					code = 9999;
				/* the others can be on the line of a move: G54, G64, G43... */
				continue;
			}
			value[c - 'A'] = v;
			set |= 1u << (c - 'A');
		}
#define SET(c) (set >> ((c) - 'A') & 1)
#define VALUE(c) (value[(c) - 'A'])
		if (code >= 0 && code <= 3)
			move = code;
		else if (code < 0 && !was && move >= 0 && (SET('X') || SET('Y') || SET('Z')) && !SET('T'))
			code = move; /* the same as before, in the files of milling machines */
		if (code == 28)
		{
			int all = !SET('X') && !SET('Y') && !SET('Z');
			if (all || SET('X'))
				at.x = shift.x = 0;
			if (all || SET('Y'))
				at.y = shift.y = 0;
			if (all || SET('Z'))
				at.z = shift.z = 0;
			err = thread_end(d);
			continue;
		}
		if (code == 92)
		{
			/* the place has another name; the machine does not move */
			if (SET('X'))
				shift.x = at.x - VALUE('X') * unit;
			if (SET('Y'))
				shift.y = at.y - VALUE('Y') * unit;
			if (SET('Z'))
				shift.z = at.z - VALUE('Z') * unit;
			if (SET('E'))
				e_at = VALUE('E') * unit;
			continue;
		}
		if (code >= 0 && code <= 3)
		{
			Point to = at;
			double fed = 0, length, turn = 0, r = 0, cx = 0, cy = 0;
			int steps = 1, draw;

			if (SET('X'))
				to.x = VALUE('X') * unit + (relative ? at.x : shift.x);
			if (SET('Y'))
				to.y = VALUE('Y') * unit + (relative ? at.y : shift.y);
			if (SET('Z'))
				to.z = VALUE('Z') * unit + (relative ? at.z : shift.z);
			if (SET('E'))
			{
				fed = VALUE('E') * unit - (e_relative ? 0 : e_at);
				e_at = e_relative ? e_at + fed : VALUE('E') * unit;
			}
			if (!(fabs(to.x) < 1e6 && fabs(to.y) < 1e6 && fabs(to.z) < 1e6))
				return MESH_ERR_BITSTREAM;
			length = sqrt((to.x - at.x) * (to.x - at.x) + (to.y - at.y) * (to.y - at.y) + (to.z - at.z) * (to.z - at.z));
			if (code >= 2 && plane == 17 && (SET('I') || SET('J') || SET('R')))
			{
				double dx = to.x - at.x, dy = to.y - at.y, chord = sqrt(dx * dx + dy * dy);
				if (SET('R') && chord > 0)
				{
					double q;
					r = fabs(VALUE('R') * unit);
					q = r * r - chord * chord / 4;
					q = q > 0 ? sqrt(q) / chord : 0;
					if ((code == 2) == (VALUE('R') > 0))
						q = -q;
					cx = at.x + dx / 2 - dy * q;
					cy = at.y + dy / 2 + dx * q;
				}
				else
				{
					cx = at.x + (SET('I') ? VALUE('I') * unit : 0);
					cy = at.y + (SET('J') ? VALUE('J') * unit : 0);
				}
				r = sqrt((at.x - cx) * (at.x - cx) + (at.y - cy) * (at.y - cy));
				if (r > 1e-6 && r < 1e6)
				{
					turn = atan2(to.y - cy, to.x - cx) - atan2(at.y - cy, at.x - cx);
					if (code == 3 && turn <= 1e-9)
						turn += 2 * PI;
					if (code == 2 && turn >= -1e-9)
						turn -= 2 * PI;
					length = sqrt(r * r * turn * turn + (to.z - at.z) * (to.z - at.z));
					steps = (int)(fabs(turn) / (2 * acos(1 - (r > 0.04 ? 0.02 / r : 0.5)))) + 1;
					if (steps > 720)
						steps = 720;
				}
			}
			draw = d->print ? fed > 0 && length > 1e-4 : code > 0 && length > 1e-9;
			if (fed > 0 && length > 1e-4)
				*extruded = 1;
			if (kind == START && d->start)
				kind = OTHER;
			if (draw && ((d->no_infill && kind == INFILL) || (d->print && kind == START)))
				draw = 0;
			if (draw)
			{
				double width = d->width, height = d->height;
				if (d->print)
				{
					if (to.z > layer + 1e-4 || to.z < layer - 1e-4)
					{
						/* the height of a layer is what is under it */
						if (to.z > layer)
							below = layer;
						else if (below >= to.z)
							below = 0;
						layer = to.z;
					}
					height = told_height > 0 ? told_height : layer - below;
					if (!(height >= 0.02))
						height = 0.2;
					if (height > 3)
						height = 3;
					width = told_width > 0 ? told_width : fed * thread / (length * height);
					if (width < height)
						width = height;
					if (width > height * 8)
						width = height * 8;
				}
				if (d->ways && (kind != d->kind || fabs(width - d->width) > d->width * 0.25 || fabs(height - d->height) > d->height * 0.1 || !same(&at, &d->way[d->ways - 1])))
					err = thread_end(d);
				if (!d->ways)
				{
					d->kind = kind;
					d->width = width;
					d->height = height;
					d->way[d->ways++] = at;
					widen(d, &at);
				}
				for (i = 1; i <= steps && err == MESH_OK; i++)
				{
					Point q = to;
					if (i < steps)
					{
						double a = turn * i / steps, c = cos(a), s = sin(a);
						q.x = cx + (at.x - cx) * c - (at.y - cy) * s;
						q.y = cy + (at.x - cx) * s + (at.y - cy) * c;
						q.z = at.z + (to.z - at.z) * i / steps;
					}
					widen(d, &q);
					err = thread_to(d, &q);
				}
			}
			else if (length > 0 && err == MESH_OK)
				err = thread_end(d);
			at = to;
		}
	}
	return err == MESH_OK ? thread_end(d) : err;
}

int mesh_read(Mesh *m, const unsigned char *data, size_t size)
{
	static const double tolerances[4] = {0.01, 0.05, 0.2, 0.2};
	const char *p = (const char *)data, *end = p + size;
	double wire = 0;
	Drawing *d;
	int pass, extruded, print = 1, start, err = MESH_ERR_MEMORY, i;

	if (size >= 4 && !memcmp(data, "GCDE", 4)) /* the binary G-code of Prusa */
		return MESH_ERR_VARIANT;
	if (memchr(data, 0, size < 4096 ? size : 4096))
		return MESH_ERR_BITSTREAM;
	d = malloc(sizeof(*d));
	if (!d)
		return MESH_ERR_MEMORY;
	/* a slicer that says what is what also says what is not of the object */
	start = !has(p, end, ";type:") && !has(p, end, "; feature:");
	for (pass = 0; pass < 4; pass++)
	{
		m->nv = m->nt = 0;
		memset(d, 0, sizeof(*d));
		d->m = m;
		d->print = print;
		d->tolerance = print ? tolerances[pass] : wire / 10;
		d->no_infill = pass == 3;
		d->start = start;
		d->kind = OTHER;
		d->width = d->height = wire;
		for (i = 0; i < 3; i++)
		{
			d->lo[i] = 1e9;
			d->hi[i] = -1e9;
		}
		err = run(d, p, end, &extruded);
		if (print && !extruded && err == MESH_OK)
		{
			/* another machine: once for the size, and once with wires that fit it */
			print = 0;
			pass--;
			continue;
		}
		if (print && !start && !d->segments && err == MESH_OK)
		{
			start = 1;
			pass--;
			continue;
		}
		if (!print && !(wire > 0) && err == MESH_OK && d->segments)
		{
			for (i = 0; i < 3; i++)
				if (d->hi[i] - d->lo[i] > wire)
					wire = d->hi[i] - d->lo[i];
			wire /= 200;
			if (!(wire > 0))
				break;
			pass--;
			continue;
		}
		if (d->segments <= MOST_SEGMENTS && err != MESH_ERR_MEMORY)
			break;
		wire *= 1.5;
	}
	free(d);
	m->z_up = 1;
	m->colored = 1;
	return err != MESH_OK ? err : m->nt ? MESH_OK : MESH_ERR_EMPTY;
}
