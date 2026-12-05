#include "core/wo_billboards.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/wo_png.h"
#include "core/wo_texfmt.h"

#define PRM_HEADER 144u
#define QUAD 4
#define KIND_TEXTURED_TRI 2
#define KIND_TEXTURED_QUAD 4  /* flat */
#define KIND_SHADED_TEXTURED_TRI 6
#define KIND_SHADED_TEXTURED_QUAD 8
#define KIND_SHADED_QUAD 7
#define KIND_SPRITE 11
#define TEXTURE_AT 8u /* in a textured quad's body: after its four corners */
#define MAX_PIECES 64

static unsigned be16(const uint8_t *p) {
    return ((unsigned)p[0] << 8) | p[1];
}

static void put_be16(uint8_t *p, unsigned v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

/* Bytes after a primitive's four-byte head and its corners (0: a sprite). */
static bool primitive_shape(unsigned kind, size_t *body, int *corners) {
    static const uint8_t count[9] = {0, 3, 3, 4, 4, 3, 3, 4, 4};
    static const uint8_t tail[9] = {0, 6, 6, 4, 6, 14, 14, 16, 18};
    *corners = 0;
    if (kind == KIND_SPRITE) {
        *body = 12;
        return true;
    }
    if (kind < 1 || kind > 8) {
        return false;
    }
    *corners = count[kind];
    *body = (size_t)count[kind] * 2u + tail[kind];
    if (!(kind & 1u)) {
        *body += 6u + (size_t)count[kind] * 2u;
    }
    return true;
}

/* --- One object ------------------------------------------------------------------------ */

typedef struct Primitive {
    size_t at;   /* into the model file */
    size_t size; /* head and body */
    unsigned kind;
    int corners;
    bool removed;
} Primitive;

typedef struct Object {
    size_t at, size;
    size_t vertices, normals;
    Primitive *primitives;
    size_t primitive_count;
    int *faces;   /* the primitives with corners, in order: what the manifest calls faces */
    size_t face_count;
    int *sprites; /* the sprites, in order */
    size_t sprite_count;
} Object;

static void object_free(Object *object) {
    free(object->primitives);
    free(object->faces);
    free(object->sprites);
    memset(object, 0, sizeof(*object));
}

/* Read the object at `at`; false when it is not one this code knows. */
static bool object_read(const uint8_t *data, size_t len, size_t at, Object *out) {
    memset(out, 0, sizeof(*out));
    if (at > len || len - at < PRM_HEADER) {
        return false;
    }
    out->at = at;
    out->vertices = be16(data + at + 16);
    out->normals = be16(data + at + 24);
    size_t count = be16(data + at + 32);
    size_t p = at + PRM_HEADER + (out->vertices + out->normals) * 8u;
    out->primitives = calloc(count ? count : 1, sizeof(Primitive));
    out->faces = calloc(count ? count : 1, sizeof(int));
    out->sprites = calloc(count ? count : 1, sizeof(int));
    if (!out->primitives || !out->faces || !out->sprites || p > len) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        if (len - p < 4) {
            return false;
        }
        unsigned kind = be16(data + p);
        size_t body = 0;
        int corners = 0;
        if (!primitive_shape(kind, &body, &corners) || len - p - 4 < body) {
            return false;
        }
        out->primitives[i] = (Primitive){p, 4 + body, kind, corners, false};
        if (corners) {
            out->faces[out->face_count++] = (int)i;
        } else {
            out->sprites[out->sprite_count++] = (int)i;
        }
        p += 4 + body;
    }
    out->primitive_count = count;
    out->size = p - at;
    return true;
}

/* --- Geometry -------------------------------------------------------------------------- */

typedef struct Vec {
    double x, y, z;
} Vec;

static Vec add(Vec a, Vec b) {
    return (Vec){a.x + b.x, a.y + b.y, a.z + b.z};
}
static Vec sub(Vec a, Vec b) {
    return (Vec){a.x - b.x, a.y - b.y, a.z - b.z};
}
static Vec scale(Vec a, double s) {
    return (Vec){a.x * s, a.y * s, a.z * s};
}
static double dot(Vec a, Vec b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
static double length(Vec a) {
    return sqrt(dot(a, a));
}

static Vec vertex(const uint8_t *data, const Object *object, unsigned index) {
    const uint8_t *v = data + object->at + PRM_HEADER + (size_t)index * 8u;
    return (Vec){(int16_t)be16(v), (int16_t)be16(v + 2), (int16_t)be16(v + 4)};
}

/* world = origin + u * eu + v * ev, fitted to the faces' corners by least squares. */
typedef struct Mapping {
    Vec origin, eu, ev;
} Mapping;

static bool fit_mapping(const uint8_t *data, const Object *object, const int *prims, size_t count,
                        Mapping *out) {
    double s[3][3] = {{0}};
    Vec r[3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    for (size_t f = 0; f < count; f++) {
        const Primitive *pr = &object->primitives[prims[f]];
        const uint8_t *b = data + pr->at + 4;
        const uint8_t *uv = b + (size_t)pr->corners * 2u + 6u;
        for (int c = 0; c < pr->corners; c++) {
            double a[3] = {1, uv[c * 2], uv[c * 2 + 1]};
            Vec p = vertex(data, object, be16(b + c * 2));
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 3; j++) {
                    s[i][j] += a[i] * a[j];
                }
                r[i] = add(r[i], scale(p, a[i]));
            }
        }
    }
    double det = s[0][0] * (s[1][1] * s[2][2] - s[1][2] * s[2][1]) -
                 s[0][1] * (s[1][0] * s[2][2] - s[1][2] * s[2][0]) +
                 s[0][2] * (s[1][0] * s[2][1] - s[1][1] * s[2][0]);
    if (fabs(det) < 1e-9) {
        return false;
    }
    double inv[3][3] = {
        {(s[1][1] * s[2][2] - s[1][2] * s[2][1]) / det, (s[0][2] * s[2][1] - s[0][1] * s[2][2]) / det,
         (s[0][1] * s[1][2] - s[0][2] * s[1][1]) / det},
        {(s[1][2] * s[2][0] - s[1][0] * s[2][2]) / det, (s[0][0] * s[2][2] - s[0][2] * s[2][0]) / det,
         (s[0][2] * s[1][0] - s[0][0] * s[1][2]) / det},
        {(s[1][0] * s[2][1] - s[1][1] * s[2][0]) / det, (s[0][1] * s[2][0] - s[0][0] * s[2][1]) / det,
         (s[0][0] * s[1][1] - s[0][1] * s[1][0]) / det}};
    Vec k[3];
    for (int i = 0; i < 3; i++) {
        k[i] = add(add(scale(r[0], inv[i][0]), scale(r[1], inv[i][1])), scale(r[2], inv[i][2]));
    }
    *out = (Mapping){k[0], k[1], k[2]};
    return length(out->eu) > 1e-6 && length(out->ev) > 1e-6;
}

/* --- Layout ---------------------------------------------------------------------------- */

/* A rectangle of the board in board units (the board is `aspect` wide and 1
 * high, x across the picture, y down it), showing part of the picture (in
 * texels) or, when not textured, the bars colour. */
typedef struct Piece {
    double x0, x1, y0, y1;
    bool textured;
    double u0, u1, v0, v1;
    bool cut_left, cut_right; /* goes on there, round a curved board */
} Piece;

typedef struct Layout {
    Piece pieces[MAX_PIECES];
    int count;
} Layout;

static void piece(Layout *l, double x0, double x1, double y0, double y1, bool textured, double u0,
                  double u1, double v0, double v1) {
    if (x1 - x0 < 1e-4 || y1 - y0 < 1e-4 || l->count == MAX_PIECES) {
        return;
    }
    l->pieces[l->count++] = (Piece){x0, x1, y0, y1, textured, u0, u1, v0, v1, false, false};
}

/* A copy of the picture's part over [x0, x1) of the board, cut to the board. */
static void picture_piece(Layout *l, double aspect, double x0, double x1, double y0, double y1,
                          const double *source) {
    double a = x0 < 0 ? 0 : x0;
    double b = x1 > aspect ? aspect : x1;
    if (b <= a) {
        return;
    }
    double w = x1 - x0;
    piece(l, a, b, y0, y1, true, source[0] + (a - x0) / w * source[2],
          source[0] + (b - x0) / w * source[2], source[1], source[1] + source[3]);
}

/* The bars: above and below the picture across the board, and beside it
 * between x0 and x1 (each cut to the board). */
static void bars(Layout *l, double aspect, double x0, double x1, double y0, double y1) {
    piece(l, 0, aspect, 0, y0, false, 0, 0, 0, 0);
    piece(l, 0, aspect, y1, 1, false, 0, 0, 0, 0);
    if (x0 > 0) {
        piece(l, 0, x0 < aspect ? x0 : aspect, y0, y1, false, 0, 0, 0, 0);
    }
    if (x1 < aspect) {
        piece(l, x1 > 0 ? x1 : 0, aspect, y0, y1, false, 0, 0, 0, 0);
    }
}

/* The bars cut at every edge of a picture piece, so that no corner of one
 * face lies partway along another's edge: the renderer leaves a crack a
 * pixel wide there at some angles. The picture pieces are never cut. */
static void split_bars(Layout *l) {
    double xs[2 * MAX_PIECES], ys[2 * MAX_PIECES];
    int nx = 0, ny = 0;
    for (int i = 0; i < l->count; i++) {
        if (l->pieces[i].textured) {
            xs[nx++] = l->pieces[i].x0;
            xs[nx++] = l->pieces[i].x1;
            ys[ny++] = l->pieces[i].y0;
            ys[ny++] = l->pieces[i].y1;
        }
    }
    Layout out;
    memset(&out, 0, sizeof(out));
    for (int i = 0; i < l->count; i++) {
        Piece p = l->pieces[i];
        if (p.textured) {
            piece(&out, p.x0, p.x1, p.y0, p.y1, true, p.u0, p.u1, p.v0, p.v1);
            continue;
        }
        /* The cuts inside the bar, in order, across and down. */
        double cx[2 * MAX_PIECES + 2], cy[2 * MAX_PIECES + 2];
        int ncx = 0, ncy = 0;
        cx[ncx++] = p.x0;
        cy[ncy++] = p.y0;
        for (int k = 0; k < nx; k++) {
            if (xs[k] > p.x0 + 1e-4 && xs[k] < p.x1 - 1e-4) {
                cx[ncx++] = xs[k];
            }
        }
        for (int k = 0; k < ny; k++) {
            if (ys[k] > p.y0 + 1e-4 && ys[k] < p.y1 - 1e-4) {
                cy[ncy++] = ys[k];
            }
        }
        cx[ncx++] = p.x1;
        cy[ncy++] = p.y1;
        for (int a = 1; a < ncx; a++) {
            for (int b = a; b > 0 && cx[b] < cx[b - 1]; b--) {
                double t = cx[b]; cx[b] = cx[b - 1]; cx[b - 1] = t;
            }
        }
        for (int a = 1; a < ncy; a++) {
            for (int b = a; b > 0 && cy[b] < cy[b - 1]; b--) {
                double t = cy[b]; cy[b] = cy[b - 1]; cy[b - 1] = t;
            }
        }
        for (int a = 0; a + 1 < ncy; a++) {
            for (int b = 0; b + 1 < ncx; b++) {
                piece(&out, cx[b], cx[b + 1], cy[a], cy[a + 1], false, 0, 0, 0, 0);
            }
        }
    }
    *l = out;
}

static void lay_out(Layout *l, const char *mode, double aspect, const double *source,
                    double stretch, double height, int tiles) {
    memset(l, 0, sizeof(*l));
    double y0 = (1 - height) / 2, y1 = y0 + height;
    double w = height * source[2] / source[3] * stretch;
    if (!strcmp(mode, "tile")) {
        if (tiles > 0) {
            double x0 = (aspect - tiles * w) / 2;
            for (int n = 0; n < tiles; n++) {
                picture_piece(l, aspect, x0 + n * w, x0 + (n + 1) * w, y0, y1, source);
            }
            bars(l, aspect, x0, x0 + tiles * w, y0, y1);
            split_bars(l);
        } else {
            double x0 = (aspect - w) / 2;
            int reach = (int)ceil(x0 / w) + 1;
            for (int n = -reach; n <= reach && l->count < MAX_PIECES - 2; n++) {
                picture_piece(l, aspect, x0 + n * w, x0 + (n + 1) * w, y0, y1, source);
            }
            bars(l, aspect, 0, aspect, y0, y1);
            split_bars(l);
        }
        return;
    }
    double x0 = (aspect - w) / 2;
    picture_piece(l, aspect, x0, x0 + w, y0, y1, source);
    bars(l, aspect, x0, x0 + w, y0, y1);
    split_bars(l);
}

/* --- Building --------------------------------------------------------------------------- */

typedef struct Built {
    WoBuf vertices;   /* new vertices, 8 bytes each */
    WoBuf primitives; /* new primitives */
    size_t vertex_count, primitive_count;
} Built;

/* The corner at p: one the object (`existing`, `first` corners) or an
 * earlier new face already has there, else a new one. Faces that meet share
 * their corners, so the renderer places them alike. */
static bool add_vertex(Built *built, Vec p, const uint8_t *existing, size_t first,
                       unsigned *index, WoError *error) {
    uint8_t v[8] = {0};
    double c[3] = {p.x, p.y, p.z};
    for (int i = 0; i < 3; i++) {
        double r = floor(c[i] + 0.5);
        int value = r < -32768 ? -32768 : r > 32767 ? 32767 : (int)r;
        put_be16(v + i * 2, (unsigned)(uint16_t)(int16_t)value);
    }
    for (size_t i = 0; existing && i < first; i++) {
        if (!memcmp(existing + i * 8u, v, 6)) {
            *index = (unsigned)i;
            return true;
        }
    }
    for (size_t i = 0; i < built->vertex_count; i++) {
        if (!memcmp(built->vertices.data + i * 8u, v, 6)) {
            *index = (unsigned)(first + i);
            return true;
        }
    }
    if (first + built->vertex_count > 0xffff) {
        return wo_fail(error, WO_ERR_FORMAT, "Too many corners for one object.");
    }
    *index = (unsigned)(first + built->vertex_count++);
    return wo_buf_append(&built->vertices, v, sizeof(v), error);
}

static int texel(double t) {
    int v = (int)floor(t + 0.5);
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

/* A board round part of a drum (a turning sign's side): its picture's columns
 * of corners, from the picture's left, each a straight line down. */
#define MAX_COLUMNS 12
typedef struct Curve {
    int count;
    double x[MAX_COLUMNS]; /* along the curve, in board units */
    Vec top[MAX_COLUMNS], bottom[MAX_COLUMNS];
} Curve;

typedef struct Board {
    const uint8_t *data;
    const Object *object;
    const WoImage *picture; /* the board's texture, BGRA; NULL when it cannot be read */
    const WoImage *shown;   /* what the game shows in its place (BGRA, any size), or NULL */
    int bar_u, bar_v;       /* a texel of the bars colour in it, or -1 */
    const Primitive *model; /* a textured face of the board: what new faces copy */
    Vec origin, sx, sy;     /* world = origin + x * sx + y * sy, x in [0, aspect], y in [0, 1] */
    double umin, umax, vmin, vmax, aspect;
    bool reversed; /* the model's corners go round the other way */
    const int *prims; /* the board's faces (primitive numbers) */
    size_t count;
    const Curve *curve; /* NULL: flat */
} Board;

/* The board's point (x, y) in board units, in the object's coordinates. */
static Vec board_point(const Board *b, double x, double y) {
    if (b->curve) {
        const Curve *c = b->curve;
        int i = 0;
        while (i + 2 < c->count && x > c->x[i + 1]) {
            i++;
        }
        double t = (x - c->x[i]) / (c->x[i + 1] - c->x[i]);
        Vec top = add(c->top[i], scale(sub(c->top[i + 1], c->top[i]), t));
        Vec bottom = add(c->bottom[i], scale(sub(c->bottom[i + 1], c->bottom[i]), t));
        return add(top, scale(sub(bottom, top), y));
    }
    return add(b->origin, add(scale(b->sx, x), scale(b->sy, y)));
}

/* A point in the object's coordinates, expressed in the board's (x, y) units. */
static bool board_coords(const Board *b, Vec p, double *x, double *y) {
    Vec d = sub(p, b->origin);
    double a = dot(b->sx, b->sx), c = dot(b->sx, b->sy), e = dot(b->sy, b->sy);
    double det = a * e - c * c;
    if (fabs(det) < 1e-12) {
        return false;
    }
    double r0 = dot(d, b->sx), r1 = dot(d, b->sy);
    *x = (e * r0 - c * r1) / det;
    *y = (a * r1 - c * r0) / det;
    return true;
}

/* A texel of the picture in the bars colour with its neighbours alike (the
 * picture is filtered when drawn), in the part of it the board uses; false
 * when there is none near enough. A bar drawn with it is lit as the picture
 * is, whatever the game does with a face's colours. Where the game shows
 * another picture in the texture's place (`b->shown`, authored artwork, at
 * any size), the texel is judged by all of that picture that covers it and
 * its neighbours: that is what the bar shows. */
#define BAR_MATCH 30 /* the most the colour of a texel and its neighbours may differ, summed */
#define BAR_NEAREST 64 /* ... where none is that near: a colour picked from another drawing of it */
static bool find_bar_texel_within(Board *b, const double *source, const uint8_t bar[3], int match,
                                  bool nearest) {
    b->bar_u = b->bar_v = -1;
    const WoImage *img = b->picture;
    if (!img) {
        return false;
    }
    int x0 = (int)fmax(1, floor(fmin(source[0], b->umin))), y0 = (int)fmax(1, floor(fmin(source[1], b->vmin)));
    int x1 = (int)fmin((double)img->width - 2, ceil(fmax(source[0] + source[2] - 1, b->umax)));
    int y1 = (int)fmin((double)img->height - 2, ceil(fmax(source[1] + source[3] - 1, b->vmax)));
    /* Of the texels alike enough, the one farthest from the picture's edges:
     * near one, the filtering reads the art beside the picture too. */
    int best = match + 1, best_room = -1;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            int room = x - x0;
            room = x1 - x < room ? x1 - x : room;
            room = y - y0 < room ? y - y0 : room;
            room = y1 - y < room ? y1 - y : room;
            room = room > 8 ? 8 : room;
            room = nearest && room > 1 ? 1 : room;
            int worst = 0;
            const WoImage *seen = b->shown ? b->shown : img;
            double sx = (double)seen->width / img->width, sy = (double)seen->height / img->height;
            int px0 = (int)floor((x - 1) * sx), px1 = (int)ceil((x + 2) * sx) - 1;
            int py0 = (int)floor((y - 1) * sy), py1 = (int)ceil((y + 2) * sy) - 1;
            px1 = px1 >= (int)seen->width ? (int)seen->width - 1 : px1;
            py1 = py1 >= (int)seen->height ? (int)seen->height - 1 : py1;
            /* (Stopping once it cannot be alike enough: a texel no better than
             * the best so far may still have more room.) */
            for (int py = py0 < 0 ? 0 : py0; py <= py1 && worst <= match; py++) {
                for (int qx = px0 < 0 ? 0 : px0; qx <= px1; qx++) {
                    const uint8_t *px = seen->pixels + ((size_t)py * seen->width + (size_t)qx) * 4;
                    int d = px[3] ? abs(px[2] - bar[0]) + abs(px[1] - bar[1]) + abs(px[0] - bar[2]) : 999;
                    worst = d > worst ? d : worst;
                }
            }
            if (worst <= match && (room > best_room || (room == best_room && worst < best))) {
                best = worst;
                best_room = room;
                b->bar_u = x;
                b->bar_v = y;
            }
        }
    }
    return b->bar_u >= 0;
}
static bool find_bar_texel(Board *b, const double *source, const uint8_t bar[3]) {
    return find_bar_texel_within(b, source, bar, BAR_MATCH, false) ||
           find_bar_texel_within(b, source, bar, BAR_NEAREST, true);
}

/* The colour the board had at its point (x, y) (board units), as the game
 * shades its faces: each triangle evenly between its corners (a quad's are
 * 0 1 2 and 1 3 2). A new face given these at its corners is shaded as the
 * board was there, so pieces side by side meet without a step. False when
 * the board's faces are not all shaded textured faces, or none is there. */
static bool board_light(const Board *b, double x, double y, uint8_t out[4]) {
    static const int triangles[2][3] = {{0, 1, 2}, {1, 3, 2}};
    if (b->curve) {
        return false; /* its faces are lit alike: the model's colours do */
    }
    for (size_t f = 0; f < b->count; f++) {
        const Primitive *p = &b->object->primitives[b->prims[f]];
        if (p->kind != KIND_SHADED_TEXTURED_QUAD && p->kind != KIND_SHADED_TEXTURED_TRI) {
            return false;
        }
    }
    for (size_t f = 0; f < b->count; f++) {
        const Primitive *p = &b->object->primitives[b->prims[f]];
        const uint8_t *body = b->data + p->at + 4;
        const uint8_t *colours = body + (size_t)p->corners * 2u + 6u + (size_t)p->corners * 2u + 2u;
        double px[QUAD], py[QUAD];
        for (int c = 0; c < p->corners; c++) {
            if (!board_coords(b, vertex(b->data, b->object, be16(body + c * 2)), &px[c], &py[c])) {
                return false;
            }
        }
        int tri_count = p->corners == QUAD ? 2 : 1;
        for (int t = 0; t < tri_count; t++) {
            const int *k = triangles[t];
            double d = (py[k[1]] - py[k[2]]) * (px[k[0]] - px[k[2]]) +
                       (px[k[2]] - px[k[1]]) * (py[k[0]] - py[k[2]]);
            if (fabs(d) < 1e-12) {
                continue;
            }
            double w0 = ((py[k[1]] - py[k[2]]) * (x - px[k[2]]) + (px[k[2]] - px[k[1]]) * (y - py[k[2]])) / d;
            double w1 = ((py[k[2]] - py[k[0]]) * (x - px[k[2]]) + (px[k[0]] - px[k[2]]) * (y - py[k[2]])) / d;
            double w2 = 1 - w0 - w1;
            const double slack = -1e-6;
            if (w0 < slack || w1 < slack || w2 < slack) {
                continue;
            }
            for (int ch = 0; ch < 3; ch++) {
                double v = w0 * colours[k[0] * 4 + ch] + w1 * colours[k[1] * 4 + ch] +
                           w2 * colours[k[2] * 4 + ch];
                out[ch] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : floor(v + 0.5));
            }
            out[3] = colours[k[0] * 4 + 3];
            return true;
        }
    }
    return false;
}

/* The texel a textured piece's corner shows (`right`, `bottom`: which corner): the picture's part, or
 * for a bar one texel of the picture in the bars colour. */
static void piece_texel(const Board *b, const Piece *p, bool right, bool bottom, int *u, int *v) {
    int u0 = texel(p->u0), u1 = texel(p->u1) - !p->cut_right, v0 = texel(p->v0), v1 = texel(p->v1) - 1;
    /* Where the picture's edge meets a bar or another tile rather than the board's edge, a texel in:
     * the game's filtering reads past the edge, into the art beside the picture on its page, and draws a
     * line of it there at a glancing angle. */
    u0 += !p->cut_left && p->x0 > 1e-4 && u1 - u0 > 2;
    u1 -= !p->cut_right && p->x1 < b->aspect - 1e-4 && u1 - u0 > 2;
    v0 += p->y0 > 1e-4 && v1 - v0 > 2;
    v1 -= p->y1 < 1 - 1e-4 && v1 - v0 > 2;
    u1 = u1 < u0 ? u0 : u1;
    v1 = v1 < v0 ? v0 : v1;
    if (!p->textured) {
        u0 = u1 = b->bar_u;
        v0 = v1 = b->bar_v;
    }
    *u = right ? u1 : u0;
    *v = bottom ? v1 : v0;
}

static bool add_piece(const Board *b, const Piece *p, const uint8_t bar[3], Built *built,
                      WoError *error) {
    /* Corners in the board's order: top left, top right, bottom left, bottom
     * right, or with the middle two swapped where the board's go round the
     * other way. */
    double xs[QUAD] = {p->x0, p->x1, p->x0, p->x1};
    double ys[QUAD] = {p->y0, p->y0, p->y1, p->y1};
    if (b->reversed) {
        xs[1] = p->x0; ys[1] = p->y1;
        xs[2] = p->x1; ys[2] = p->y0;
    }
    unsigned index[QUAD];
    size_t first = b->object->vertices;
    for (int c = 0; c < QUAD; c++) {
        if (!add_vertex(built, board_point(b, xs[c], ys[c]),
                        b->data + b->object->at + PRM_HEADER, first, &index[c], error)) {
            return false;
        }
    }
    const uint8_t *model = b->data + b->model->at;
    size_t model_tex = (size_t)b->model->corners * 2u;
    const uint8_t *colours = model + 4 + model_tex + 6 + model_tex + 2; /* after the pad */
    bool shaded = b->model->kind == KIND_SHADED_TEXTURED_QUAD ||
                  b->model->kind == KIND_SHADED_TEXTURED_TRI;
    if (p->textured || b->bar_u >= 0) {
        /* A textured quad like the board's: the picture's part, or for a bar
         * one texel of the picture in the bars colour. */
        uint8_t face[44] = {0};
        size_t size = shaded ? 44u : 32u;
        put_be16(face, shaded ? KIND_SHADED_TEXTURED_QUAD : KIND_TEXTURED_QUAD);
        face[2] = model[2];
        face[3] = model[3];
        memcpy(face + 4 + TEXTURE_AT, model + 4 + model_tex, 6);
        memcpy(face + 4 + TEXTURE_AT + 6 + QUAD * 2, model + 4 + model_tex + 6 + model_tex, 2);
        if (!shaded) {
            memcpy(face + 4 + TEXTURE_AT + 6 + QUAD * 2 + 2, colours, 4);
        }
        for (int c = 0; c < QUAD; c++) {
            put_be16(face + 4 + c * 2, index[c]);
            bool right = xs[c] == p->x1, bottom = ys[c] == p->y1;
            int u, v;
            piece_texel(b, p, right, bottom, &u, &v);
            if (shaded) {
                uint8_t light[4];
                const uint8_t *src = board_light(b, xs[c], ys[c], light)
                                         ? light
                                         : colours + (c < b->model->corners ? c : 0) * 4;
                memcpy(face + 4 + TEXTURE_AT + 6 + QUAD * 2 + 2 + c * 4, src, 4);
            }
            face[4 + TEXTURE_AT + 6 + c * 2] = (uint8_t)u;
            face[4 + TEXTURE_AT + 6 + c * 2 + 1] = (uint8_t)v;
        }
        built->primitive_count++;
        return wo_buf_append(&built->primitives, face, size, error);
    }
    /* A bar: a plain shaded quad in the bars colour, lit as the board is (the PC
     * game takes a textured face's colours as they are: 255 leaves the picture
     * as it is). */
    uint8_t face[4 + 24];
    put_be16(face, KIND_SHADED_QUAD);
    face[2] = model[2];
    face[3] = model[3];
    for (int c = 0; c < QUAD; c++) {
        put_be16(face + 4 + c * 2, index[c]);
        uint8_t here[4];
        const uint8_t *light = board_light(b, xs[c], ys[c], here)
                                   ? here
                                   : colours + (shaded && c < b->model->corners ? c * 4 : 0);
        for (int k = 0; k < 3; k++) {
            unsigned value = (unsigned)bar[k] * light[k] / 255u;
            face[4 + 8 + c * 4 + k] = (uint8_t)(value > 255 ? 255 : value);
        }
        face[4 + 8 + c * 4 + 3] = light[3];
    }
    built->primitive_count++;
    return wo_buf_append(&built->primitives, face, sizeof(face), error);
}

static bool parse_colour(const char *text, uint8_t out[3]) {
    if (!text || text[0] != '#' || strlen(text) != 7) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        unsigned value = 0;
        for (int j = 1; j <= 2; j++) {
            char c = text[i * 2 + j];
            value = value * 16 + (unsigned)(c >= '0' && c <= '9'   ? c - '0'
                                           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                                  : 0);
        }
        out[i] = (uint8_t)value;
    }
    return true;
}

static double number_at(const WoJson *array, size_t i) {
    return wo_json_as_number(wo_json_at(array, i), 0);
}

/* A sprite takes the picture's proportions (times the stretch) at its scale. */
static void lay_out_sprite(uint8_t *model_bytes, const Object *object, const WoJson *entry,
                           size_t *changed) {
    const WoJson *sprites = wo_json_get(entry, "sprites");
    const WoJson *source = wo_json_get(entry, "source");
    double sw = number_at(source, 2), sh = number_at(source, 3);
    if (sw <= 0 || sh <= 0) {
        return;
    }
    double stretch = strcmp(wo_json_str(entry, "mode", ""), "stretch")
                         ? 1
                         : (double)wo_json_int(entry, "stretch", 100) / 100;
    double height_scale = (double)wo_json_int(entry, "scale", 100) / 100;
    for (size_t i = 0; i < wo_json_length(sprites); i++) {
        int64_t n = wo_json_as_int(wo_json_at(sprites, i), -1);
        if (n < 0 || (size_t)n >= object->sprite_count) {
            continue;
        }
        uint8_t *b = model_bytes + object->primitives[object->sprites[n]].at + 4;
        double height = be16(b + 4) * height_scale;
        double width = height * sw / sh * stretch;
        put_be16(b + 2, (unsigned)fmin(65535, floor(width + 0.5)));
        put_be16(b + 4, (unsigned)fmin(65535, floor(height + 0.5)));
        ++*changed;
    }
}

/* A board the game's own code fills (Talon's Reach's: its routine writes a
 * quarter of one picture into each of the four panels' texture coordinates
 * at every step, so the panels must stay the object's first faces, four
 * corners each). Instead its corners move: the board narrows about its
 * middle to the picture's proportions (`aspect`, width over height), and
 * plain faces in the bars colour, lit as the panels are, fill the two sides
 * after the panels. The corners' vertical place is kept. */
static bool lay_out_routine_board(uint8_t *copy, const Object *object, const WoJson *entry,
                                  Built *built, size_t *changed, WoError *error) {
    if (object->face_count < 4 || object->vertices < 4) {
        return true;
    }
    /* The middle: the corner all four panels share. */
    int middle = -1;
    for (size_t v = 0; v < object->vertices && middle < 0; v++) {
        int shared = 0;
        for (int f = 0; f < 4; f++) {
            const Primitive *p = &object->primitives[object->faces[f]];
            const uint8_t *b = copy + p->at + 4;
            for (int c = 0; c < p->corners; c++) {
                shared += be16(b + c * 2) == v;
            }
        }
        middle = shared == 4 ? (int)v : -1;
    }
    const Primitive *panel = &object->primitives[object->faces[0]];
    if (middle < 0 || panel->kind != KIND_SHADED_TEXTURED_QUAD) {
        return true;
    }
    Vec centre = vertex(copy, object, (unsigned)middle);
    double reach = 0, top = 1e9, bottom = -1e9;
    for (size_t v = 0; v < object->vertices; v++) {
        Vec p = vertex(copy, object, (unsigned)v);
        reach = fmax(reach, hypot(p.x - centre.x, p.z - centre.z));
        top = fmin(top, p.y);
        bottom = fmax(bottom, p.y);
    }
    double aspect = wo_json_as_number(wo_json_get(entry, "aspect"), 1);
    double factor = reach > 0 ? (bottom - top) * aspect / (2 * reach) : 1;
    if (factor >= 1 || factor <= 0) {
        return true;
    }
    /* The corners on each side (as far out as the board reaches), before
     * they move: a bar runs between their old and new places. */
    enum { MOST = 16 };
    unsigned side_index[2][MOST];
    Vec side_old[2][MOST];
    int side_count[2] = {0, 0};
    Vec axis = {0, 0, 0};
    for (size_t v = 0; v < object->vertices; v++) {
        Vec p = vertex(copy, object, (unsigned)v);
        if (hypot(p.x - centre.x, p.z - centre.z) < reach * 0.9) {
            continue;
        }
        if (axis.x == 0 && axis.z == 0) {
            axis = (Vec){p.x - centre.x, 0, p.z - centre.z};
        }
        int side = (p.x - centre.x) * axis.x + (p.z - centre.z) * axis.z < 0;
        if (side_count[side] == MOST) {
            return true;
        }
        /* Kept in order down the side. */
        int at = side_count[side]++;
        while (at > 0 && side_old[side][at - 1].y > p.y) {
            side_old[side][at] = side_old[side][at - 1];
            side_index[side][at] = side_index[side][at - 1];
            at--;
        }
        side_old[side][at] = p;
        side_index[side][at] = (unsigned)v;
    }
    if (side_count[0] < 2 || side_count[1] < 2) {
        return true;
    }
    /* Narrow: every corner's distance across from the middle, scaled. */
    for (size_t v = 0; v < object->vertices; v++) {
        uint8_t *corner = copy + object->at + PRM_HEADER + v * 8u;
        Vec p = vertex(copy, object, (unsigned)v);
        double x = centre.x + (p.x - centre.x) * factor, z = centre.z + (p.z - centre.z) * factor;
        put_be16(corner, (unsigned)(uint16_t)(int16_t)floor(x + 0.5));
        put_be16(corner + 4, (unsigned)(uint16_t)(int16_t)floor(z + 0.5));
    }
    uint8_t bar[3];
    if (!parse_colour(wo_json_str(entry, "bars", NULL), bar)) {
        ++*changed;
        return true; /* see-through bars: the board is narrower, nothing more */
    }
    /* The panels' way round: a bar's corners go round as they do. */
    const uint8_t *pb = copy + panel->at + 4;
    Vec a = vertex(copy, object, be16(pb)), b = vertex(copy, object, be16(pb + 2)),
        c = vertex(copy, object, be16(pb + 4));
    Vec n = {(b.y - a.y) * (c.z - a.z) - (b.z - a.z) * (c.y - a.y),
             (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z),
             (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)};
    const uint8_t *light = pb + TEXTURE_AT + 6 + QUAD * 2 + 2;
    const uint8_t *existing = copy + object->at + PRM_HEADER;
    for (int side = 0; side < 2; side++) {
        for (int k = 0; k + 1 < side_count[side]; k++) {
            /* Outer top, inner top, outer bottom, inner bottom: the inner
             * corners are the panels' own. */
            unsigned index[QUAD];
            if (!add_vertex(built, side_old[side][k], existing, object->vertices, &index[0], error) ||
                !add_vertex(built, side_old[side][k + 1], existing, object->vertices, &index[2],
                            error)) {
                return false;
            }
            index[1] = side_index[side][k];
            index[3] = side_index[side][k + 1];
            Vec ot = side_old[side][k], ob = side_old[side][k + 1];
            Vec it = vertex(copy, object, index[1]);
            Vec e1 = {it.x - ot.x, it.y - ot.y, it.z - ot.z};
            Vec e2 = {ob.x - ot.x, ob.y - ot.y, ob.z - ot.z};
            Vec m = {e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z,
                     e1.x * e2.y - e1.y * e2.x};
            if (m.x * n.x + m.y * n.y + m.z * n.z < 0) {
                unsigned t = index[0]; index[0] = index[1]; index[1] = t;
                t = index[2]; index[2] = index[3]; index[3] = t;
            }
            uint8_t face[4 + 24];
            put_be16(face, KIND_SHADED_QUAD);
            face[2] = copy[panel->at + 2];
            face[3] = copy[panel->at + 3];
            for (int q = 0; q < QUAD; q++) {
                put_be16(face + 4 + q * 2, index[q]);
                for (int ch = 0; ch < 3; ch++) {
                    unsigned value = (unsigned)bar[ch] * light[q * 4 + ch] / 255u;
                    face[4 + 8 + q * 4 + ch] = (uint8_t)(value > 255 ? 255 : value);
                }
                face[4 + 8 + q * 4 + 3] = light[q * 4 + 3];
            }
            built->primitive_count++;
            if (!wo_buf_append(&built->primitives, face, sizeof(face), error)) {
                return false;
            }
        }
    }
    ++*changed;
    return true;
}

/* The authored picture placed exactly where a texture lies on its sheet. */
static const char *shown_over(const WoJson *shown, const WoCmp *frames, unsigned number,
                              const WoImage *picture) {
    const WoJson *places = wo_json_get(shown, "places");
    uint32_t x = 0, y = 0, per_word = 1;
    if (!wo_json_length(places) ||
        !wo_tim_origin(frames->data + frames->offsets[number], frames->sizes[number], &x, &y,
                       &per_word, NULL) ||
        x < 320) {
        return NULL;
    }
    int64_t left = ((int64_t)x - 320) * per_word;
    for (size_t i = 0; i < wo_json_length(places); i++) {
        const WoJson *place = wo_json_at(places, i);
        if (wo_json_int(place, "page", -1) == left / 256 && wo_json_int(place, "x", -1) == left % 256 &&
            wo_json_int(place, "y", -1) == y && wo_json_int(place, "width", -1) == picture->width &&
            wo_json_int(place, "height", -1) == picture->height) {
            return wo_json_str(place, "path", NULL);
        }
    }
    return NULL;
}

/* The columns of a curved board: the corners that share a place across the
 * picture, its highest and lowest. False when that is not what they are. */
static bool read_curve(const Board *b, Curve *c, double *aspect) {
    int us[MAX_COLUMNS], lowest[MAX_COLUMNS], highest[MAX_COLUMNS];
    memset(c, 0, sizeof(*c));
    for (size_t f = 0; f < b->count; f++) {
        const Primitive *p = &b->object->primitives[b->prims[f]];
        const uint8_t *body = b->data + p->at + 4;
        const uint8_t *uv = body + (size_t)p->corners * 2u + 6u;
        for (int k = 0; k < p->corners; k++) {
            int u = uv[k * 2], v = uv[k * 2 + 1], i = 0;
            Vec at = vertex(b->data, b->object, be16(body + k * 2));
            /* (A texel's slack: the game's own coordinates are not quite even.) */
            while (i < c->count && abs(us[i] - u) > 2) {
                i++;
            }
            if (i == c->count) {
                if (c->count == MAX_COLUMNS) {
                    return false;
                }
                c->count++;
                us[i] = u;
                lowest[i] = highest[i] = v;
                c->top[i] = c->bottom[i] = at;
            }
            if (v < lowest[i]) {
                lowest[i] = v;
                c->top[i] = at;
            }
            if (v > highest[i]) {
                highest[i] = v;
                c->bottom[i] = at;
            }
        }
    }
    /* A column goes all the way down: corners partway round a panel's edge do not make one. */
    double whole = 0;
    for (int i = 0; i < c->count; i++) {
        whole = fmax(whole, highest[i] - lowest[i]);
    }
    int kept = 0;
    for (int i = 0; i < c->count; i++) {
        if (highest[i] - lowest[i] > whole * 0.8) {
            us[kept] = us[i];
            c->top[kept] = c->top[i];
            c->bottom[kept++] = c->bottom[i];
        }
    }
    c->count = kept;
    if (c->count < 2) {
        return false;
    }
    for (int i = 1; i < c->count; i++) {
        for (int k = i; k > 0 && us[k] < us[k - 1]; k--) {
            int u = us[k]; us[k] = us[k - 1]; us[k - 1] = u;
            Vec t = c->top[k]; c->top[k] = c->top[k - 1]; c->top[k - 1] = t;
            t = c->bottom[k]; c->bottom[k] = c->bottom[k - 1]; c->bottom[k - 1] = t;
        }
    }
    double height = 0, along = 0;
    for (int i = 0; i < c->count; i++) {
        height += length(sub(c->bottom[i], c->top[i])) / c->count;
    }
    if (height < 1) {
        return false;
    }
    for (int i = 0; i < c->count; i++) {
        along += i ? length(sub(c->top[i], c->top[i - 1])) / height : 0;
        c->x[i] = along;
        double own = length(sub(c->bottom[i], c->top[i]));
        if (fabs(own - height) > 0.05 * height || (i && along - c->x[i - 1] < 1e-3)) {
            return false;
        }
    }
    *aspect = along;
    return true;
}

/* The pieces cut where the board bends. */
static void follow_curve(Layout *l, const Curve *c) {
    Layout out;
    memset(&out, 0, sizeof(out));
    for (int i = 0; i < l->count; i++) {
        Piece p = l->pieces[i];
        double from = p.x0;
        for (int k = 1; k < c->count; k++) {
            bool last = k + 1 == c->count || c->x[k] > p.x1 - 1e-3;
            if (c->x[k] < from + 1e-3 && !last) {
                continue;
            }
            double to = last ? p.x1 : c->x[k];
            int before = out.count;
            double u0 = p.u0 + (p.u1 - p.u0) * (from - p.x0) / (p.x1 - p.x0);
            double u1 = p.u0 + (p.u1 - p.u0) * (to - p.x0) / (p.x1 - p.x0);
            piece(&out, from, to, p.y0, p.y1, p.textured, u0, u1, p.v0, p.v1);
            if (out.count > before) {
                out.pieces[before].cut_left = from > p.x0 + 1e-6;
                out.pieces[before].cut_right = to < p.x1 - 1e-6;
            }
            from = to;
            if (last) {
                break;
            }
        }
    }
    *l = out;
}

/* The board as the game draws it from a texture made for it at a level's load (runtime board_faces.c):
 * its object, shape, layout and picture, then each corner of its faces as written, with its place on
 * the board. One line each, in BOARDS.TXT beside the track's archive. */
static bool list_board(const Board *b, int object, const WoJson *entry, const double *source,
                       const Layout *layout, WoBuf *out, WoError *error) {
    char line[256];
    int n = snprintf(line, sizeof(line), "board %d %.6f %s %d %d %d %d %d %d %d %d\n", object, b->aspect,
                     wo_json_str(entry, "mode", "fit"), (int)wo_json_int(entry, "stretch", 100),
                     (int)wo_json_int(entry, "scale", 100), (int)wo_json_int(entry, "tiles", 0),
                     (int)source[0], (int)source[1], (int)source[2], (int)source[3], layout->count * QUAD);
    if (n <= 0 || (size_t)n >= sizeof(line)) {
        return wo_fail(error, WO_ERR_INTERNAL, "A board's line is too long.");
    }
    if (!wo_buf_append(out, line, (size_t)n, error)) {
        return false;
    }
    for (int i = 0; i < layout->count; i++) {
        const Piece *p = &layout->pieces[i];
        for (int c = 0; c < QUAD; c++) {
            bool right = c & 1, bottom = c >> 1;
            double x = right ? p->x1 : p->x0, y = bottom ? p->y1 : p->y0;
            Vec at = board_point(b, x, y);
            int u, v;
            piece_texel(b, p, right, bottom, &u, &v);
            n = snprintf(line, sizeof(line), "%d %d %d %.6f %.6f %d %d\n", (int)floor(at.x + 0.5),
                         (int)floor(at.y + 0.5), (int)floor(at.z + 0.5), x, y, u, v);
            if (n <= 0 || (size_t)n >= sizeof(line)) {
                return wo_fail(error, WO_ERR_INTERNAL, "A board's corner is too long.");
            }
            if (!wo_buf_append(out, line, (size_t)n, error)) {
                return false;
            }
        }
    }
    return true;
}

/* Lay out one board of `object`: its faces are marked removed and the new
 * ones go into `built`; boards drawn from a texture of their own are listed in
 * `listed` (or not, when NULL). False only for lack of memory. */
static bool lay_out_board(const uint8_t *data, Object *object, int index, const WoJson *entry,
                          const WoCmp *frames, const WoJson *shown, Built *built, size_t *changed,
                          WoBuf *listed, WoError *error) {
    const WoJson *faces = wo_json_get(entry, "faces");
    const WoJson *source_json = wo_json_get(entry, "source");
    int prims[64];
    size_t count = 0;
    const Primitive *model = NULL;
    int model_prim = -1;
    for (size_t i = 0; i < wo_json_length(faces) && count < 64; i++) {
        int64_t n = wo_json_as_int(wo_json_at(faces, i), -1);
        if (n < 0 || (size_t)n >= object->face_count) {
            return true; /* not this archive's board */
        }
        const Primitive *p = &object->primitives[object->faces[n]];
        if (p->kind & 1u) {
            return true; /* untextured */
        }
        if (!model && (p->kind == KIND_TEXTURED_QUAD || p->kind == KIND_SHADED_TEXTURED_QUAD ||
                       p->kind == KIND_TEXTURED_TRI || p->kind == KIND_SHADED_TEXTURED_TRI)) {
            model = p;
            model_prim = object->faces[n];
        }
        prims[count++] = object->faces[n];
    }
    double source[4];
    for (int i = 0; i < 4; i++) {
        source[i] = number_at(source_json, (size_t)i);
    }
    Board b = {data, object, NULL, NULL, -1, -1, model, {0, 0, 0}, {0, 0, 0}, {0, 0, 0},
               255, 0, 255, 0, 1, false, prims, count, NULL};
    if (!count || !model || source[2] <= 0 || source[3] <= 0) {
        return true;
    }
    for (size_t f = 0; f < count; f++) {
        const Primitive *p = &object->primitives[prims[f]];
        const uint8_t *uv = data + p->at + 4 + (size_t)p->corners * 2u + 6u;
        for (int c = 0; c < p->corners; c++) {
            b.umin = fmin(b.umin, uv[c * 2]);
            b.umax = fmax(b.umax, uv[c * 2]);
            b.vmin = fmin(b.vmin, uv[c * 2 + 1]);
            b.vmax = fmax(b.vmax, uv[c * 2 + 1]);
        }
    }
    if (b.umax <= b.umin || b.vmax <= b.vmin) {
        return true;
    }
    /* One affine mapping fits every face when the board shows one copy of its
     * picture. When its faces repeat the picture side by side (like Valparaiso's
     * three-panel overhead boards), one face gives the picture's axes and all
     * faces' corners span the board's rectangle on that plane. */
    Mapping map;
    Curve curve;
    bool curved = wo_json_bool(entry, "curved", false);
    if (curved && !read_curve(&b, &curve, &b.aspect)) {
        return true;
    }
    b.curve = curved ? &curve : NULL;
    bool fitted = !curved && fit_mapping(data, object, prims, count, &map);
    if (fitted) {
        double residual = 0;
        for (size_t f = 0; f < count; f++) {
            const Primitive *p = &object->primitives[prims[f]];
            const uint8_t *body = data + p->at + 4;
            const uint8_t *uv = body + (size_t)p->corners * 2u + 6u;
            for (int c = 0; c < p->corners; c++) {
                Vec want = add(map.origin, add(scale(map.eu, uv[c * 2]), scale(map.ev, uv[c * 2 + 1])));
                double d = length(sub(want, vertex(data, object, be16(body + c * 2))));
                residual = d > residual ? d : residual;
            }
        }
        double span = fmax(length(map.eu) * (b.umax - b.umin), length(map.ev) * (b.vmax - b.vmin));
        fitted = residual <= 0.04 * span;
    }
    if (curved) {
        /* Its columns are its place. */
    } else if (fitted) {
        b.aspect = length(map.eu) * (b.umax - b.umin) / (length(map.ev) * (b.vmax - b.vmin));
        b.origin = add(map.origin, add(scale(map.eu, b.umin), scale(map.ev, b.vmin)));
        b.sx = scale(map.eu, (b.umax - b.umin) / b.aspect);
        b.sy = scale(map.ev, b.vmax - b.vmin);
    } else {
        if (!fit_mapping(data, object, &model_prim, 1, &map)) {
            return true;
        }
        Vec su = scale(map.eu, 1.0 / length(map.eu));
        Vec tv = scale(map.ev, 1.0 / length(map.ev));
        double cdot = dot(su, tv);
        double det = 1.0 - cdot * cdot;
        if (det < 0.25) {
            return true;
        }
        Vec p0 = vertex(data, object, be16(data + model->at + 4));
        double smin = 1e18, smax = -1e18, tmin = 1e18, tmax = -1e18, plane_err = 0;
        for (size_t f = 0; f < count; f++) {
            const Primitive *p = &object->primitives[prims[f]];
            const uint8_t *body = data + p->at + 4;
            for (int c = 0; c < p->corners; c++) {
                Vec d = sub(vertex(data, object, be16(body + c * 2)), p0);
                double r0 = dot(d, su), r1 = dot(d, tv);
                double s = (r0 - cdot * r1) / det;
                double t = (r1 - cdot * r0) / det;
                Vec on_plane = add(scale(su, s), scale(tv, t));
                double err = length(sub(d, on_plane));
                plane_err = err > plane_err ? err : plane_err;
                smin = fmin(smin, s);
                smax = fmax(smax, s);
                tmin = fmin(tmin, t);
                tmax = fmax(tmax, t);
            }
        }
        double width = smax - smin, height = tmax - tmin;
        if (width <= 1e-4 || height <= 1e-4 || plane_err > 0.10 * height) { /* (a banner may bulge a little) */
            return true;
        }
        b.aspect = width / height;
        b.origin = add(p0, add(scale(su, smin), scale(tv, tmin)));
        b.sx = scale(su, height);
        b.sy = scale(tv, height);
    }
    size_t model_tex = (size_t)model->corners * 2u;
    const uint8_t *muv = data + model->at + 4 + model_tex + 6;
    double turn = (double)(muv[2] - muv[0]) * (muv[5] - muv[1]) -
                  (double)(muv[3] - muv[1]) * (muv[4] - muv[0]);
    b.reversed = turn < 0;

    Layout layout;
    lay_out(&layout, wo_json_str(entry, "mode", "fit"), b.aspect, source,
            (double)wo_json_int(entry, "stretch", 100) / 100,
            (double)wo_json_int(entry, "scale", 100) / 100, (int)wo_json_int(entry, "tiles", 0));
    if (curved) {
        follow_curve(&layout, &curve);
    }
    uint8_t bar[3];
    bool coloured = parse_colour(wo_json_str(entry, "bars", NULL), bar);
    WoImage picture = {0}, shown_picture = {0};
    unsigned number = be16(data + model->at + 4 + model_tex);
    if (coloured && frames && number < frames->count &&
        wo_tim_decode_bgra(frames->data + frames->offsets[number], frames->sizes[number], &picture,
                           NULL)) {
        b.picture = &picture;
        char key[16];
        snprintf(key, sizeof(key), "%u", number);
        const char *path = wo_json_as_str(wo_json_get(shown, key), NULL);
        path = path ? path : shown_over(shown, frames, number, &picture);
        if (path && wo_png_read(path, WO_PIXELS_BGRA, &shown_picture, NULL)) {
            b.shown = &shown_picture;
        }
        find_bar_texel(&b, source, bar);
    }
    bool ok = true;
    for (int i = 0; ok && i < layout.count; i++) {
        if (layout.pieces[i].textured || coloured) {
            ok = add_piece(&b, &layout.pieces[i], bar, built, error);
        }
    }
    /* Drawn from its own texture: a board with bars, all of them a texel of its picture. */
    if (ok && listed && coloured && b.bar_u >= 0) {
        ok = list_board(&b, index, entry, source, &layout, listed, error);
    }
    wo_image_free(&picture);
    wo_image_free(&shown_picture);
    if (!ok) {
        return false;
    }
    for (size_t f = 0; f < count; f++) {
        object->primitives[prims[f]].removed = true;
    }
    ++*changed;
    return true;
}

/* The object, laid out, appended to out. */
static bool write_object(const uint8_t *data, Object *object, const WoJson *entries, int index,
                         const WoCmp *frames, const WoJson *shown, WoBuf *out, size_t *changed,
                         WoBuf *listed, WoError *error) {
    Built built = {{0}, {0}, 0, 0};
    uint8_t *copy = malloc(object->at + object->size);
    if (!copy) {
        return wo_fail(error, WO_ERR_INTERNAL, "Out of memory.");
    }
    memcpy(copy, data, object->at + object->size);
    bool ok = true;
    for (size_t i = 0; ok && i < wo_json_length(entries); i++) {
        const WoJson *entry = wo_json_at(entries, i);
        if (wo_json_int(entry, "object", -1) != index) {
            continue;
        }
        if (wo_json_get(entry, "sprites")) {
            lay_out_sprite(copy, object, entry, changed);
        } else if (wo_json_bool(entry, "routine", false)) {
            ok = lay_out_routine_board(copy, object, entry, &built, changed, error);
        } else {
            ok = lay_out_board(data, object, index, entry, frames, shown, &built, changed, listed, error);
        }
    }
    size_t removed = 0;
    for (size_t i = 0; i < object->primitive_count; i++) {
        removed += object->primitives[i].removed;
    }
    uint8_t header[PRM_HEADER];
    memcpy(header, copy + object->at, PRM_HEADER);
    size_t vertices = object->vertices + built.vertex_count;
    size_t primitives = object->primitive_count - removed + built.primitive_count;
    if (ok && (vertices > 0xffff || primitives > 0xffff)) {
        ok = wo_fail(error, WO_ERR_FORMAT, "An object grew too large.");
    }
    if (ok) {
        put_be16(header + 16, (unsigned)vertices);
        put_be16(header + 32, (unsigned)primitives);
        const uint8_t *points = copy + object->at + PRM_HEADER;
        ok = wo_buf_append(out, header, PRM_HEADER, error) &&
             wo_buf_append(out, points, object->vertices * 8u, error) &&
             wo_buf_append(out, built.vertices.data, built.vertices.len, error) &&
             wo_buf_append(out, points + object->vertices * 8u, object->normals * 8u, error);
    }
    for (size_t i = 0; ok && i < object->primitive_count; i++) {
        const Primitive *p = &object->primitives[i];
        if (!p->removed) {
            ok = wo_buf_append(out, copy + p->at, p->size, error);
        }
    }
    ok = ok && wo_buf_append(out, built.primitives.data, built.primitives.len, error);
    wo_buf_free(&built.vertices);
    wo_buf_free(&built.primitives);
    free(copy);
    return ok;
}

bool wo_billboards_apply(const WoJson *entries, const WoJson *shown, WoBuf *archive,
                         size_t *changed, WoError *error) {
    return wo_billboards_apply_listed(entries, shown, archive, changed, NULL, error);
}

bool wo_billboards_apply_listed(const WoJson *entries, const WoJson *shown, WoBuf *archive,
                                size_t *changed, WoBuf *listed, WoError *error) {
    size_t laid = 0;
    if (changed) {
        *changed = 0;
    }
    if (!wo_json_length(entries)) {
        return true;
    }
    WoWad wad = {0};
    if (!wo_wad_parse(archive->data, archive->len, &wad, NULL)) {
        return true;
    }
    const WoWadEntry *models = wo_wad_find(&wad, "scene.prm");
    if (!models) {
        wo_wad_free(&wad);
        return true;
    }
    const uint8_t *prm = archive->data + models->offset;
    const WoWadEntry *textures = wo_wad_find(&wad, "scene.cmp");
    WoCmp frames = {0};
    bool have_frames = textures && wo_cmp_decode(archive->data + textures->offset, textures->size,
                                                 &frames, NULL);
    WoBuf rebuilt = {0};
    bool ok = true;
    int index = 0;
    for (size_t at = 0; ok && at < models->size; index++) {
        Object object;
        if (!object_read(prm, models->size, at, &object)) {
            object_free(&object);
            /* Not a model file this code reads: leave the archive alone. */
            wo_buf_free(&rebuilt);
            wo_cmp_free(&frames);
            wo_wad_free(&wad);
            return true;
        }
        bool edited = false;
        for (size_t i = 0; !edited && i < wo_json_length(entries); i++) {
            edited = wo_json_int(wo_json_at(entries, i), "object", -1) == index;
        }
        ok = edited ? write_object(prm, &object, entries, index, have_frames ? &frames : NULL,
                                   shown, &rebuilt, &laid, listed, error)
                    : wo_buf_append(&rebuilt, prm + at, object.size, error);
        at += object.size;
        object_free(&object);
    }
    /* The archive again, with the new model file. */
    WoBuf out = {0};
    ok = ok && wo_buf_append(&out, archive->data, wad.entries[0].offset, error);
    for (size_t i = 0; ok && i < wad.count; i++) {
        const WoWadEntry *entry = &wad.entries[i];
        bool mine = entry == models;
        const uint8_t *bytes = mine ? rebuilt.data : archive->data + entry->offset;
        size_t size = mine ? rebuilt.len : entry->size;
        ok = wo_buf_append(&out, bytes, size, error);
        if (ok) {
            wo_put_le32(out.data + entry->record, (uint32_t)size);
            wo_put_le32(out.data + entry->record + 4, (uint32_t)size);
        }
    }
    if (ok) {
        wo_buf_free(archive);
        *archive = out;
        memset(&out, 0, sizeof(out));
        if (changed) {
            *changed = laid;
        }
    }
    wo_buf_free(&out);
    wo_buf_free(&rebuilt);
    wo_cmp_free(&frames);
    wo_wad_free(&wad);
    return ok;
}
