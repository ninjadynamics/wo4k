/* Billboards laid out by choice (manifests/billboard-layout.json).
 *
 * The 1996 artwork was laid over the trackside boards with little regard for
 * its proportions: a square picture can be stretched over a board three
 * times as wide. The maintainer's billboard page (wo4k-build billboards)
 * records for each board how its picture should fill it instead, and
 * wo4k-build billboard-layout turns that into the manifest.
 *
 * Nothing of the pictures changes: the boards themselves do. A board's faces
 * in the track's scenery models are replaced by new ones over the same
 * rectangle of the same plane:
 *   - fit: one face showing the picture at its own proportions, the board's
 *     full height, centred;
 *   - stretch: the same at a percentage of those proportions, and at a scale
 *     of the board's height;
 *   - tile: faces side by side from the centre, filling the board or a set
 *     number of them, at the stretch and scale chosen; those cut by the
 *     board's edges show the part of the picture that falls inside.
 * Where the picture leaves part of the board bare, faces in the bars colour
 * fill it: faces like the picture's that all show one texel of it in that
 * colour (with its neighbours alike), so they are lit as the picture is;
 * where the picture has no such texel, plain faces in that colour, lit as
 * the board was. With no colour (see-through bars) the board is bare there
 * and whatever is behind it shows. The part of the
 * picture used is the one chosen on the page (all of it, its visible part,
 * or an area). Every new face takes the drawing settings of the board's own
 * (its texture, palette and page, flags and colours), so it is drawn as the
 * board was. A sprite (a picture that always faces the camera) takes a new
 * width and height instead.
 *
 * A board the game's own code fills ("routine": Talon's Reach's four-panel
 * boards, which show the lucky cat) cannot lose its panels: the game writes
 * their texture coordinates at every step. Its corners move instead,
 * narrowing it about its middle to the picture's proportions ("aspect"),
 * with faces in the bars colour beside it.
 *
 * A board round part of a drum ("curved": the sides of Sagarmatha's turning
 * signs) is laid out along its curve, cut where it bends.
 *
 * A board is named by its object and faces in the installed archive, which
 * the boards and moves of wo_boards.h make: the layout comes after them. */
#ifndef WO_BILLBOARDS_H
#define WO_BILLBOARDS_H

#include "core/wo_base.h"
#include "core/wo_json.h"

/* Lay out the boards `entries` (a track's list of the manifest) in the
 * track archive `archive`, which is replaced. `shown` (optional) names the
 * pictures the game shows in place of the archive's scenery textures
 * ({"<texture number>": "<PNG path>"}: authored artwork; and "places", an array
 * of {"page", "x", "y", "width", "height", "path"}, for artwork placed on the
 * track's sheet where a texture lies): a bar's texel is
 * found where that picture, not the archive's, is in the bars colour. *changed (optional) counts the
 * boards laid out; a board this code cannot read is left as it is. Only
 * running out of memory fails. */
bool wo_billboards_apply(const WoJson *entries, const WoJson *shown, WoBuf *archive,
                         size_t *changed, WoError *error);

/* The same, and each board with bars listed in `listed` (appended, text), for the game to draw from a
 * texture of its own made as a level loads (BOARDS.TXT beside the track's archive: "board" lines of
 * object, aspect, mode, stretch, scale, tiles, source x y w h and corner count; then each corner of its
 * faces as written: x y z in the object's units, its place on the board x (0..aspect) and y (0..1),
 * and the texel u v it shows). */
bool wo_billboards_apply_listed(const WoJson *entries, const WoJson *shown, WoBuf *archive,
                                size_t *changed, WoBuf *listed, WoError *error);

#endif
