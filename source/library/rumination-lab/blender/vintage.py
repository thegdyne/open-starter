# Renders the vintage set with Blender: Bakelite, tarnished brass, chipped enamel and brushed aluminium, after old
# tape recorders, amplifiers and modular synths. The parts, colours and wear are in vintage.json. From the top of the repo:
#
#   blender --background --python-exit-code 1 --python source/library/rumination-lab/blender/vintage.py -- --all
#
#   A whole plugin window's background, from its front.json (sizes and boxes in window pixels), beside that file, with
#   the strips it uses:  -- --front <folder>/front.json     It has every shadow in it, so the window draws no shadows.
#
#   --new renders only what has no picture yet, --only <id> one part or surface, --set module every part whose name starts so, --samples 32 is a quick look, --force renders what is unchanged too.
#
# It is apart from build_library.py because that re-renders every picture when its script or theme.json changes. It
# borrows that script's light, so the two sets sit together. Pictures go in vintage/, not page/, because every plugin
# carries all of page/. vintage/gallery.html shows them.
import argparse, ast, hashlib, json, math, os, shutil, sys
import bpy
from mathutils import Matrix

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_library as lib

OUT = os.path.join(HERE, "..", "vintage")


def turned(degrees, axis="Z"):
    return Matrix.Rotation(math.radians(degrees), 4, axis)


# ---- shapes ----

def rounded(points, radius, steps=6):
    # An outline with its corners eased: each becomes a short curve reaching `radius` along both sides, or half of a
    # shorter one.
    made = [points[0]]
    for before, corner, after in zip(points, points[1:], points[2:]):
        ends = []
        for other in (before, after):
            dx, dy = other[0] - corner[0], other[1] - corner[1]
            length = math.hypot(dx, dy)
            reach = min(radius, length / 2) / length
            ends.append((corner[0] + dx * reach, corner[1] + dy * reach))
        for k in range(steps + 1):
            t = k / steps
            made.append(tuple((1 - t) ** 2 * a + 2 * t * (1 - t) * c + t ** 2 * b for a, c, b in zip(ends[0], corner, ends[1])))
    return made + [points[-1]]


def lathe(profile, mat, sides=160):
    # A turned shape: (radius, height) points from the middle of the top, out and down, to the middle of the bottom.
    rings = profile[1:-1]
    verts = [(0, 0, profile[0][1])]
    for r, z in rings:
        verts += [(r * math.cos(2 * math.pi * k / sides), r * math.sin(2 * math.pi * k / sides), z) for k in range(sides)]
    verts.append((0, 0, profile[-1][1]))
    at = lambda ring, k: 1 + ring * sides + k % sides
    last = len(rings) - 1
    faces = [(0, at(0, k), at(0, k + 1)) for k in range(sides)]
    for ring in range(last):
        faces += [(at(ring, k), at(ring + 1, k), at(ring + 1, k + 1), at(ring, k + 1)) for k in range(sides)]
    faces += [(at(last, k + 1), at(last, k), len(verts) - 1) for k in range(sides)]
    mesh = bpy.data.meshes.new("Lathe")
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    obj = bpy.data.objects.new("Lathe", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    return soften(obj)


def soften(obj):
    # Smooth across curves, crisp at real corners. The materials round those off.
    for face in obj.data.polygons:
        face.use_smooth = True
    split = obj.modifiers.new("Split", "EDGE_SPLIT")
    split.split_angle = math.radians(35)
    return obj


def extruded(outline, width, mat):
    # A side view, (y, z) anticlockwise, made `width` wide across x.
    obj = lib.prism(outline, -width / 2, width / 2, mat)
    for v in obj.data.vertices:
        y, z, x = v.co
        v.co = (x, y, z)
    obj.data.update()
    return soften(obj)


# ---- materials ----

def surface(n, edge=0.03, reach=0.25):
    # What wear follows: the normal with its corners rounded, how much of a corner this is, and how deep in a crevice.
    geometry = n.add("ShaderNodeNewGeometry")
    normal = n.add("ShaderNodeBevel", {"Radius": edge}, samples=8).outputs["Normal"]
    lean = n.add("ShaderNodeVectorMath", {0: normal, 1: geometry.outputs["Normal"]}, operation="DOT_PRODUCT").outputs["Value"]
    open_sky = n.add("ShaderNodeAmbientOcclusion", {"Distance": reach}, samples=12).outputs["AO"]
    corner = n.maths("MULTIPLY", n.span(lean, 0.985, 0.82), n.span(open_sky, 0.55, 0.85))
    crevice = n.span(open_sky, 0.80, 0.35)
    return normal, corner, crevice


def local(n, shift=0.0):
    # Where on the part this is, moved by `shift` so two of them don't wear alike.
    place = n.add("ShaderNodeTexCoord").outputs["Object"]
    return n.add("ShaderNodeVectorMath", {0: place, 1: (shift, shift * 0.7, shift * 1.3)}, operation="ADD").outputs["Vector"]


def hairlines(n, place, turn, low=0.66, high=0.72):
    return n.span(n.noise(n.stretch(place, (0.9, 34, 1), math.radians(turn)), 1.4, 2.0, 0.35), low, high)


def bakelite(theme, colour="burgundy", shift=0.0, worn="#8a4a4c", polish=1.0):
    # Moulded and polished once: a faint marbling, dull where fingers have been, dust in the corners. polish 0 is matt.
    n = lib.Nodes("Bakelite")
    normal, corner, crevice = surface(n, 0.035, 0.22)
    place = local(n, shift)
    marble = n.noise(place, 2.6, 6.0, 0.62)
    base = n.blend(1.0, lib.srgb(theme[colour]), n.ramp(marble, [(0.30, (0.62, 0.55, 0.55, 1)), (0.52, (1, 1, 1, 1)), (0.72, (1.45, 1.30, 1.25, 1))]), "MULTIPLY")
    rubbed = n.noise(place, 5.5, 5.0, 0.6)
    lines = n.maths("MAXIMUM", hairlines(n, place, 28), hairlines(n, place, -51))
    base = n.blend(n.maths("MULTIPLY", corner, 0.30), base, lib.srgb(worn))
    dust = n.maths("MULTIPLY", crevice, n.span(n.noise(place, 9.0, 4.0), 0.32, 0.62, 0.25, 0.75))
    base = n.blend(dust, base, lib.srgb("#5a4634"))
    rough = n.maths("ADD", n.span(rubbed, 0.35, 0.68, 0.17 + 0.25 * (1 - polish), 0.40 + 0.15 * (1 - polish)), n.maths("ADD", n.maths("MULTIPLY", lines, 0.14), n.maths("MULTIPLY", dust, 0.4)))
    bumps = n.maths("SUBTRACT", n.maths("MULTIPLY", n.noise(place, 34.0, 3.0), 0.5), n.maths("MULTIPLY", lines, 0.5))
    return n.finish(Base_Color=base, Roughness=rough, Coat_Weight=n.span(dust, 0.0, 0.5, 0.55 * polish, 0.0), Coat_Roughness=0.09,
                    Specular_IOR_Level=0.55, Normal=n.bump(bumps, 0.10, 0.012, normal))


def old_metal(theme, polish=0.5, spun=False, shift=0.0, kind="old_brass", dulled="tarnish", shine="#f1d691"):
    # Gone dull in patches, black in the corners and bright where it gets touched. polish 1 is looked after. Brass,
    # unless told another colour.
    n = lib.Nodes("Old metal")
    normal, corner, crevice = surface(n, 0.035, 0.30)
    place = local(n, shift)
    bright = lib.srgb(theme[kind])
    cloud = n.maths("ADD", n.maths("MULTIPLY", n.noise(place, 1.8, 6.0, 0.62), 0.6), n.maths("MULTIPLY", n.noise(place, 8.0, 5.0, 0.65), 0.4))
    brown = n.span(cloud, 0.36 + 0.10 * (1 - polish), 0.60 + 0.12 * (1 - polish), 0.95 - 0.55 * polish, 0.0)
    tone = n.blend(brown, bright, lib.srgb(theme[dulled]))
    pits = n.span(n.noise(place, 26.0, 3.0, 0.55), 0.66, 0.74)
    tone = n.blend(n.maths("MULTIPLY", pits, 0.75 - 0.4 * polish), tone, [c * 0.4 for c in lib.srgb(theme[dulled])[:3]] + [1])
    tone = n.blend(n.maths("MULTIPLY", corner, 0.75), tone, lib.srgb(shine))
    grime = n.maths("MULTIPLY", crevice, n.span(n.noise(place, 7.0, 4.0), 0.30, 0.55, 0.55, 1.0))
    tone = n.blend(grime, tone, lib.srgb(theme["dirt"]))
    lines = n.maths("MAXIMUM", hairlines(n, place, 17), hairlines(n, place, 73))
    rough = n.maths("ADD", n.span(cloud, 0.35, 0.65, 0.46 - 0.12 * polish, 0.26 - 0.08 * polish),
                    n.maths("ADD", n.maths("MULTIPLY", lines, 0.12), n.maths("MULTIPLY", grime, 0.4)))
    height = n.maths("SUBTRACT", n.maths("MULTIPLY", n.noise(place, 15.0, 4.0), 0.4), n.maths("ADD", n.maths("MULTIPLY", lines, 0.35), pits))
    values = dict(Base_Color=tone, Metallic=n.span(grime, 0.2, 0.9, 1.0, 0.0), Roughness=rough)
    if spun:
        xyz = n.add("ShaderNodeSeparateXYZ", {"Vector": n.add("ShaderNodeTexCoord").outputs["Object"]})
        x, y = xyz.outputs["X"], xyz.outputs["Y"]
        reach = n.maths("SQRT", n.maths("ADD", n.maths("MULTIPLY", x, x), n.maths("MULTIPLY", y, y)), 0.0)
        rings = n.noise(n.add("ShaderNodeCombineXYZ", {"X": reach}).outputs["Vector"], 60.0, 2.0, 0.6)
        height = n.maths("ADD", height, n.maths("MULTIPLY", rings, 0.6))
        values["Anisotropic"] = 0.7
        values["Tangent"] = n.add("ShaderNodeTangent", direction_type="RADIAL", axis="Z").outputs["Tangent"]
    return n.finish(Normal=n.bump(height, 0.16, 0.014, normal), **values)


def chrome(theme, polish=0.7, shift=0.0):
    return old_metal(theme, polish, shift=shift, kind="chrome", dulled="chrome_dull", shine="#f4f6f8")


def spun_metal(theme, shift=0.0):
    return old_metal(theme, 0.95, spun=True, shift=shift, kind="chrome", dulled="chrome_dull", shine="#f4f6f8")


def black(theme, shift=0.0, polish=1.0):
    return bakelite(theme, "bakelite", shift, worn="#4a4640", polish=polish)


def brushed(theme, colour):
    # Aluminium, brushed along X: long fine lines, a few deeper ones, fingermarks.
    n = lib.Nodes("Brushed")
    place = n.add("ShaderNodeNewGeometry").outputs["Position"]
    fine = n.noise(n.stretch(place, (0.35, 85, 1)), 1.0, 5.0, 0.7)
    broad = n.noise(n.stretch(place, (0.12, 14, 1)), 1.0, 4.0, 0.6)
    marks = n.noise(place, 0.7, 5.0, 0.6)
    deep = n.span(n.noise(n.stretch(place, (0.25, 48, 1)), 1.7, 2.0, 0.3), 0.69, 0.74)
    grain = n.maths("ADD", n.maths("MULTIPLY", fine, 0.6), n.maths("MULTIPLY", broad, 0.4))
    tone = n.blend(1.0, lib.srgb(theme[colour]), n.ramp(grain, [(0.34, (0.66, 0.66, 0.66, 1)), (0.66, (1.12, 1.12, 1.12, 1))]), "MULTIPLY")
    tone = n.blend(n.maths("MULTIPLY", deep, 0.35), tone, lib.srgb(theme["chrome_dull"]))
    rough = n.maths("ADD", n.span(grain, 0.35, 0.65, 0.42, 0.28), n.span(marks, 0.50, 0.70, 0.0, 0.12))
    return n.finish(Base_Color=tone, Metallic=1.0, Roughness=rough, Normal=n.bump(n.maths("SUBTRACT", grain, deep), 0.22, 0.012))


def enamel(theme, colour, chips=0.62, grime=0.5, part=False):
    # Stove enamel on steel: a slight orange peel, yellowed and grubby in patches, chipped through to the metal. A
    # higher `chips` leaves fewer; from 0.9 there are none. `part` is for something small, whose edges show.
    n = lib.Nodes("Enamel")
    if part:
        normal, corner, crevice = surface(n, 0.02, 0.2)
        place = local(n)
    else:
        geometry = n.add("ShaderNodeNewGeometry")
        normal, place = geometry.outputs["Normal"], geometry.outputs["Position"]
    base = lib.srgb(theme[colour])
    age = n.maths("ADD", n.maths("MULTIPLY", n.noise(place, 0.32, 4.0, 0.6), 0.6), n.maths("MULTIPLY", n.noise(place, 1.9, 6.0, 0.65), 0.4))
    paint = n.blend(1.0, base, n.ramp(age, [(0.32, (0.80, 0.74, 0.64, 1)), (0.50, (1, 1, 1, 1)), (0.68, (1.12, 1.12, 1.10, 1))]), "MULTIPLY")
    # Grime: soft smears, and specks held in the texture.
    smear = n.span(n.noise(n.stretch(place, (0.7, 1.5, 1), math.radians(35)), 0.9, 7.0, 0.68), 0.52, 0.74)
    specks = n.span(n.noise(place, 19.0, 2.0, 0.5), 0.70, 0.76)
    dirty = n.maths("MULTIPLY", n.maths("MAXIMUM", smear, specks), grime * 0.7)
    paint = n.blend(dirty, paint, lib.srgb("#4c3a24"))
    lines = n.maths("MAXIMUM", hairlines(n, place, 21, 0.72, 0.76), hairlines(n, place, -64, 0.73, 0.77))
    paint = n.blend(n.maths("MULTIPLY", lines, 0.22), paint, lib.srgb("#f0e6cf"))
    # Chips: ragged, and only in some places. A dark rim, where the coat broke, goes round the bare metal.
    where = n.span(n.noise(place, 0.42, 2.0), 0.50, 0.62)
    ragged = n.maths("MULTIPLY", n.noise(n.stretch(place, (1.0, 1.7, 1)), 2.3, 9.0, 0.60), n.maths("ADD", 0.55, n.maths("MULTIPLY", where, 0.45)))
    rim, bare = n.span(ragged, chips - 0.018, chips - 0.004), n.span(ragged, chips, chips + 0.006)
    if part:
        bare = n.maths("MAXIMUM", bare, n.maths("MULTIPLY", corner, n.span(n.noise(place, 6.0, 4.0), 0.50, 0.58)))
        paint = n.blend(n.maths("MULTIPLY", crevice, 0.6), paint, lib.srgb("#4c3a24"))
    paint = n.blend(n.maths("MULTIPLY", rim, 0.75), paint, lib.srgb("#3a2716"))
    worn = n.noise(place, 7.0, 5.0, 0.65)
    steel = n.blend(n.span(worn, 0.50, 0.66), lib.srgb(theme["bare_metal"]), lib.srgb("#6a5a4a"))
    colours = n.blend(bare, paint, steel)
    rough = n.maths("ADD", n.span(age, 0.35, 0.65, 0.40, 0.27), n.maths("MULTIPLY", n.maths("MAXIMUM", dirty, lines), 0.25))
    height = n.maths("SUBTRACT", n.maths("MULTIPLY", n.noise(place, 12.0, 3.0, 0.5), 0.12), n.maths("ADD", bare, n.maths("MULTIPLY", lines, 0.10)))
    return n.finish(Base_Color=colours, Metallic=n.maths("MULTIPLY", bare, 0.85), Roughness=rough, Specular_IOR_Level=0.4,
                    Coat_Weight=n.span(n.maths("MAXIMUM", bare, dirty), 0.0, 0.4, 0.30, 0.0), Coat_Roughness=0.16,
                    Normal=n.bump(height, 0.45, 0.02, normal))


# ---- parts ----

def screw(theme, at, comp):
    # A domed brass screw with its slot cut right through. Each frame is another screw: its own angle and wear.
    number = round(at * (comp["frames"] - 1))
    dome = [(math.sin(math.radians(a)), 0.12 + 0.34 * math.cos(math.radians(a))) for a in range(0, 91, 5)]
    head = lathe([(0, dome[0][1])] + dome[1:] + [(1.0, 0.0), (0, 0.0)], old_metal(theme, 0.25, shift=3.7 * number + 1))
    lib.cut(head, 0, 0, 2.4, 0.23, 0.13, 1.0)
    turn = turned((24, 67, 121, 158)[number % 4])
    for part in (head, head.modifiers["Cut"].object):
        part.matrix_world = turn
    return [head]


def knob(theme, at, comp):
    # A burgundy skirt with a pointer, four groups of ribs for the fingers, and a dished brass cap.
    plastic = bakelite(theme)
    parts = [lathe(rounded([(0, 0.11), (0.83, 0.11), (0.85, 0.0), (0, 0.0)], 0.03), plastic),
             soften(lib.prism([(-0.12, 0.79), (0.12, 0.79), (0.02, 0.985), (-0.02, 0.985)], 0.0, 0.10, plastic)),
             lathe(rounded([(0, 0.47), (0.665, 0.47), (0.70, 0.05), (0, 0.05)], 0.06), plastic)]
    for group in (45, 135, 225, 315):
        for k in range(-3, 4):
            rib = lib.slab(0, 0.725, 0.040, 0.13, 0.06, 0.42, plastic, 0.018, 0.012)
            rib.matrix_world = turned(group + 7.5 * k - 90)
            parts.append(rib)
    cap = rounded([(0, 0.475), (0.26, 0.482), (0.41, 0.535), (0.455, 0.575), (0.515, 0.575), (0.54, 0.53), (0.54, 0.38), (0, 0.38)], 0.05)
    parts.append(lathe(cap, old_metal(theme, 0.8, spun=True, shift=2)))
    # A gilt line in the skirt, so it reads at a glance, at any size.
    parts.append(lib.slab(0, 0.835, 0.045, 0.23, 0.09, 0.118, lib.plain(theme["dial"], 0.5, glow=0.25), 0.02))
    return parts


def dial(theme, at, comp):
    # The scale behind the knob, 0 to 10 over its 270 degrees, printed in red. A knob 0.56 of its size fits inside.
    ink = lib.plain(theme["dial_red"], 0.55)
    parts = [lathe(rounded([(0, 0.06), (0.985, 0.06), (1.0, 0.0), (0, 0.0)], 0.02), enamel(theme, "dial", 0.90, 0.35, part=True))]
    for k in range(41):
        angle, main = 225 - 6.75 * k, k % 4 == 0
        tick = lib.slab(0, 0.665 if main else 0.645, 0.030 if main else 0.012, 0.11 if main else 0.07, 0.05, 0.063, ink)
        tick.matrix_world = turned(angle - 90)
        parts.append(tick)
        if main:
            number = lib.engraved(str(k // 4), 0.21, 0.05, 0.063, ink)
            number.location.x, number.location.y = 0.835 * math.cos(math.radians(angle)), 0.835 * math.sin(math.radians(angle))
            parts.append(number)
    return parts


def button(theme, at, comp):
    # A square burgundy button in a brass surround, its symbol filled with gilt. On, it is down and the symbol glows.
    lit = at > 0.5
    surround = lib.slab(0, 0, 2.02, 2.02, 0.0, 0.32, old_metal(theme, 0.65, shift=5), 0.36, 0.085)
    lib.cut(surround, 0, 0, 1.56, 1.56, -0.1, 1.0, corner=0.20)
    top = 0.44 if lit else 0.68
    parts = [surround, lib.slab(0, 0, 1.62, 1.62, 0.0, 0.05, lib.plain("#070504", 0.9), 0.2),
             lib.slab(0, 0, 1.34, 1.34, 0.03, top, bakelite(theme, shift=2), 0.15, 0.09)]
    glow = theme[comp["colour"]]
    fill = lib.plain(glow, 0.3, glow=7.0) if lit else lib.plain(theme["gilt"], 0.38, coat=0.3)
    for part in lib.symbol(comp["symbol"], top - 0.03, top + 0.008, fill):
        part.matrix_world = Matrix.Diagonal((1.55, 1.55, 1.0, 1.0))
        parts.append(part)
    if lit:
        bpy.ops.object.light_add(type="POINT", location=(0, 0, top + 0.25))
        lamp = bpy.context.active_object
        lamp.data.energy = 3.0
        lamp.data.color = lib.srgb(glow)[:3]
        lamp.data.shadow_soft_size = 0.3
    return parts


def chevrons(side, height, mat):
    # Two arrowheads on the rocker, pointing at its top (side 1) or bottom (-1).
    made = []
    for y in (0.40, 0.525):
        outline = [(-0.15, y), (0, y + 0.09), (0.15, y), (0.15, y + 0.055), (0, y + 0.145), (-0.15, y + 0.055)]
        made.append(lib.prism([(side * a, side * b) for a, b in outline], height - 0.03, height + 0.008, mat))
    return made


def rocker(theme, at, comp):
    # A long rocker in a brass-edged slot, dished in the middle: top pressed, level, bottom pressed. The arrow at the
    # pressed end glows.
    frame = lib.slab(0, 0, 1.00, 2.06, 0.0, 0.32, old_metal(theme, 0.65, shift=8), 0.17, 0.07)
    lib.cut(frame, 0, 0, 0.76, 1.82, -0.1, 1.0, corner=0.09)
    floor = lib.slab(0, 0, 0.82, 1.88, 0.0, 0.05, lib.plain("#070504", 0.9), 0.09)
    plastic, high = bakelite(theme, shift=6), 0.56
    top = [(0.82, 0.02), (0.82, 0.50), (0.785, high)]
    steps = 40
    for k in range(steps + 1):
        y = 0.36 - 0.72 * k / steps
        top.append((y, high - 0.17 * (0.5 + 0.5 * math.cos(math.pi * y / 0.36))))
    body = extruded(top + [(-0.785, high), (-0.82, 0.50), (-0.82, 0.02)], 0.68, plastic)
    moving = [body]
    for side in (1, -1):
        for y in (0.705, 0.740, 0.775):
            moving.append(lib.slab(0, side * y, 0.52, 0.016, high - 0.03, high + 0.022, plastic, 0.007, 0.005))
        on = (side == 1 and at < 0.25) or (side == -1 and at > 0.75)
        fill = lib.plain(theme[comp["colour"]], 0.3, glow=7.0) if on else lib.plain(theme["gilt"], 0.38, coat=0.3)
        moving += chevrons(side, high, fill)
    pivot = Matrix.Translation((0, 0, 0.12))
    tilt = pivot @ turned((at - 0.5) * 15, "X") @ pivot.inverted()
    for part in moving:
        part.matrix_world = tilt
    return [frame, floor] + moving


def slide(theme, at, comp):
    # A slide switch let into the panel, as on an old tape deck: a dark slot edged in chrome, a spring blade down the
    # middle, and a wedge of a silver lever. Its 13 frames have exact places for a switch of 2, 3, 4, 5 or 7 positions.
    edge = lib.slab(0, 0, 0.94, 2.06, 0.0, 0.24, chrome(theme, 0.75, 4), 0.10, 0.06)
    lib.cut(edge, 0, 0, 0.66, 1.78, -0.1, 1.0, corner=0.04)
    parts = [edge, lib.slab(0, 0, 0.72, 1.84, -0.30, -0.26, lib.plain("#080706", 0.7), 0.04),
             lib.slab(0, 0, 0.13, 1.84, -0.27, -0.18, chrome(theme, 0.3, 9))]
    # The slot's walls, so it has depth.
    wall = lib.slab(0, 0, 0.76, 1.88, -0.30, 0.02, lib.plain("#12100e", 0.55), 0.06)
    lib.cut(wall, 0, 0, 0.66, 1.78, -1.0, 1.0, corner=0.04)
    y = 0.56 - 1.12 * at
    silver = chrome(theme, 0.85, 6)
    lever = extruded([(y - 0.31, -0.20), (y + 0.31, -0.20), (y + 0.31, 0.30), (y + 0.12, 0.60), (y - 0.12, 0.60), (y - 0.31, 0.30)], 0.58, silver)
    grip = lib.slab(0, y, 0.44, 0.12, 0.57, 0.612, lib.plain("#15120f", 0.45, coat=0.3), 0.02, 0.008)
    line = lib.slab(0, y, 0.40, 0.030, 0.60, 0.622, lib.plain(theme["dial"], 0.5, glow=0.2), 0.01)
    return parts + [wall, lever, grip, line]


def knob_spun(theme, at, comp):
    # Tall and fluted, on a wide skirt with a white line; a spun aluminium cap sunk in its top.
    plastic = black(theme)
    rim = rounded([(0, 0.74), (0.55, 0.74), (0.565, 0.83), (0.64, 0.83), (0.675, 0.76), (0.675, 0.55), (0, 0.55)], 0.03)
    return [lathe(rounded([(0, 0.12), (0.965, 0.09), (1.0, 0.0), (0, 0.0)], 0.04), plastic),
            lib.fluted(0.75, 0.08, 0.72, 0.69, 28, 0.07, plastic), lathe(rim, plastic),
            lathe(rounded([(0, 0.755), (0.54, 0.755), (0.545, 0.70), (0, 0.70)], 0.02), spun_metal(theme, 1)),
            lib.slab(0, 0.87, 0.05, 0.24, 0.07, 0.125, lib.plain(theme["dial"], 0.5, glow=0.25), 0.02)]


def knob_scallop(theme, at, comp):
    # Eight finger scoops round a glossy black grip, a big spun cap, and a white dot on the grip and on the skirt.
    plastic, white = black(theme, 3), lib.plain(theme["dial"], 0.5, glow=0.25)
    edge = []
    for k in range(320):
        a = 2 * math.pi * k / 320
        r = 0.83 - 0.11 * (0.5 - 0.5 * math.cos(8 * a)) ** 1.4
        edge.append((r * math.cos(a), r * math.sin(a)))
    return [lathe(rounded([(0, 0.17), (0.78, 0.17), (0.97, 0.08), (1.0, 0.0), (0, 0.0)], 0.05), plastic),
            soften(lib.prism(edge, 0.08, 0.66, plastic)),
            lathe(rounded([(0, 0.685), (0.52, 0.685), (0.54, 0.60), (0, 0.60)], 0.03), spun_metal(theme, 4)),
            lib.disc(0.055, 0.60, 0.672, white, at=(0, 0.675)), lib.disc(0.050, 0.05, 0.135, white, at=(0, 0.915))]


def knob_split(theme, at, comp):
    # Matt black, its top in two halves with a step between them that points, a notch in the skirt and a white square.
    plastic = black(theme, 6, polish=0.15)
    skirt = lathe(rounded([(0, 0.13), (0.95, 0.11), (1.0, 0.0), (0, 0.0)], 0.05), plastic)
    lib.cut(skirt, 0, 0.95, 0.055, 0.24, -0.2, 1.0)
    half = [(0.795 * math.cos(math.radians(a)), 0.795 * math.sin(math.radians(a))) for a in range(90, 271, 3)]
    # The cutter comes too, so the notch turns with the knob.
    return [skirt, skirt.modifiers["Cut"].object, lib.fluted(0.86, 0.09, 0.62, 0.81, 16, 0.06, plastic),
            soften(lib.prism(half, 0.55, 0.70, plastic)),
            lib.slab(0.075, 0.70, 0.12, 0.12, 0.58, 0.632, lib.plain(theme["dial"], 0.5, glow=0.25), 0.005)]


def knob_bar(theme, at, comp):
    # A glossy bar to hold, narrowing to a pointer, across a low dome. It goes on dial_black, at 0.66 of its size.
    plastic = black(theme, 8)
    side = [(0.20, -0.93), (0.27, -0.50), (0.22, 0.25), (0.11, 0.76), (0.035, 0.96)]
    outline = [(0, -0.93)] + side + [(-x, y) for x, y in reversed(side)] + [(0, -0.93)]
    bar = lib.prism(rounded(outline, 0.12)[:-1], 0.05, 0.72, plastic)
    return [lathe(rounded([(0, 0.34), (0.55, 0.30), (0.90, 0.14), (0.97, 0.0), (0, 0.0)], 0.12), plastic),
            lib.smooth(bar, None, 0.05), lib.slab(0, 0.77, 0.035, 0.28, 0.70, 0.735, lib.plain(theme["dial"], 0.5, glow=0.3), 0.015)]


def dial_black(theme, at, comp):
    # A glossy black skirt with 0 to 10 in white, for the bar knob. It stays still.
    white = lib.plain(theme["dial"], 0.5, glow=0.15)
    parts = [lathe(rounded([(0, 0.10), (0.70, 0.10), (0.97, 0.05), (1.0, 0.0), (0, 0.0)], 0.03), black(theme, 9))]
    for k in range(11):
        a = math.radians(225 - 27 * k)
        number = lib.engraved(str(k), 0.25, 0.03, 0.112, white)
        number.location.x, number.location.y = 0.835 * math.cos(a), 0.835 * math.sin(a)
        parts.append(number)
    return parts


def knob_amp(theme, at, comp):
    # A guitar amplifier's: the numbers are on the skirt and turn with it, read against a mark above the knob.
    plastic, white = black(theme, 11), lib.plain(theme["dial"], 0.5, glow=0.15)
    parts = [lathe(rounded([(0, 0.17), (0.60, 0.16), (0.96, 0.07), (1.0, 0.0), (0, 0.0)], 0.04), plastic),
             lib.fluted(0.54, 0.10, 0.74, 0.48, 26, 0.07, plastic),
             lathe(rounded([(0, 0.755), (0.41, 0.755), (0.425, 0.70), (0, 0.70)], 0.02), spun_metal(theme, 7))]
    for k in range(11):
        # At k tenths of its travel the knob has turned 27k - 135 degrees clockwise, and k is at the top.
        angle = 27 * k - 45
        number = lib.engraved(str(k), 0.27, 0.05, 0.165, white)
        number.location.x, number.location.y = 0.775 * math.cos(math.radians(angle)), 0.775 * math.sin(math.radians(angle))
        number.rotation_euler = (0, 0, math.radians(angle - 90))
        parts.append(number)
    return parts


def knob_mini(theme, at, comp):
    # A modular synth's: a small round-topped black cap with a white dot, on a nickel washer. For grids of them.
    dome = rounded([(0, 0.98), (0.42, 0.95), (0.70, 0.78), (0.80, 0.50), (0.83, 0.08), (0, 0.08)], 0.16)
    return [lathe(rounded([(0, 0.12), (0.96, 0.12), (1.0, 0.0), (0, 0.0)], 0.04), chrome(theme, 0.7, 2)), lathe(dome, black(theme, 13)),
            lib.disc(0.095, 0.50, 0.93, lib.plain(theme["dial"], 0.5, glow=0.35), at=(0, 0.52))]


def socket(theme, at, comp):
    # A jack socket with a ring of light round it, for the ends of a matrix's rows and columns: off, and with sound there.
    ring = [(math.cos(2 * math.pi * k / 96), math.sin(2 * math.pi * k / 96)) for k in range(96)]
    glow = lib.plain(theme[comp["colour"]], 0.3, glow=6.0) if at > 0.5 else lib.plain("#2a241c", 0.2, coat=0.6)
    body = rounded([(0, -0.34), (0.40, -0.34), (0.40, 0.36), (0.60, 0.36), (0.64, 0.14), (0.97, 0.14), (1.0, 0.0), (1.0, -0.40), (0, -0.40)], 0.03)
    return [lathe(body, chrome(theme, 0.75, 5)), lib.disc(0.41, -0.36, -0.20, lib.plain("#050403", 0.9)),
            lib.band([(0.86 * x, 0.86 * y) for x, y in ring], [(0.71 * x, 0.71 * y) for x, y in ring], 0.10, 0.165, glow)]


def toggle(theme, at, comp):
    # A toggle switch on its hexagon nut: up, middle (end on) and down.
    metal, bright = chrome(theme, 0.65, 12), chrome(theme, 0.9, 14)
    nut = [(0.68 * math.cos(math.radians(a)), 0.68 * math.sin(math.radians(a))) for a in range(0, 360, 60)]
    bat = lathe(rounded([(0, 1.14), (0.15, 1.13), (0.185, 0.95), (0.105, 0.10), (0.105, 0.0), (0, 0.0)], 0.08), bright, 64)
    bat.matrix_world = Matrix.Translation((0, 0, 0.24)) @ turned((at - 0.5) * 92, "X")
    return [lathe(rounded([(0, 0.05), (0.80, 0.05), (0.82, 0.0), (0, 0.0)], 0.02), metal), soften(lib.prism(nut, 0.03, 0.20, metal)),
            lathe(rounded([(0, 0.30), (0.40, 0.30), (0.43, 0.15), (0, 0.15)], 0.03), metal),
            lathe(rounded([(0, 0.40), (0.20, 0.38), (0.30, 0.28), (0, 0.28)], 0.06), bright), bat]



def meter(theme, at, comp):
    # A moving-coil meter with its zero in the middle, - to +, in a square black Bakelite case: how far, and which way,
    # something is pushed. The needle swings 48 degrees each way. An odd number of frames has one exactly at 0.
    case, ink, red = black(theme, 15), lib.plain("#17130f", 0.6), lib.plain(theme["dial_red"], 0.55)
    ring = lambda r, start=0, stop=360, step=3: [(r * math.cos(math.radians(a)), r * math.sin(math.radians(a))) for a in range(start, stop + 1, step)]
    body = lib.slab(0, 0, 2.0, 2.0, 0.0, 0.26, case, 0.17, 0.05)
    lib.cut(body, 0, 0, 1.62, 1.62, -0.1, 1.0, corner=0.8099)
    parts = [body, lathe([(0, 0.10), (0.84, 0.10), (0.84, 0.0), (0, 0.0)], lib.plain(theme["meter_face"], 0.6, glow=0.22))]
    # The bezel, rounded over and standing proud of the case.
    rim = lib.band(ring(0.93)[:-1], ring(0.80)[:-1], 0.05, 0.44, case)
    parts.append(lib.smooth(rim, None, 0.045))
    # A screw in each corner, no two turned alike.
    for k, (x, y) in enumerate(((-1, 1), (1, 1), (-1, -1), (1, -1))):
        head = lib.disc(0.105, 0.20, 0.315, chrome(theme, 0.6, 20 + k), 0.03, at=(0.83 * x, 0.83 * y))
        slot = lib.slab(0, 0, 0.16, 0.030, 0.30, 0.319, lib.plain("#0b0908", 0.8))
        slot.matrix_world = Matrix.Translation((0.83 * x, 0.83 * y, 0)) @ turned((31, 112, 74, 158)[k])
        parts += [head, slot]

    # The scale, about the needle's pivot: black below 0, red above it, a long mark at 0 and at each end.
    pivot, reach, floor, top = -0.36, 0.84, 0.095, 0.108
    place = lambda angle: Matrix.Translation((0, pivot, 0)) @ turned(angle)
    for side, mat in ((1, ink), (-1, red)):
        arc = range(90, 90 + side * 49, side * 2)
        points = [((reach + wide) * math.cos(math.radians(a)), pivot + (reach + wide) * math.sin(math.radians(a))) for wide, way in ((0.016, 1), (-0.016, -1)) for a in list(arc)[::way]]
        parts.append(lib.prism(points if side == 1 else points[::-1], floor, top, mat))
        for k in range(1, 6):
            long = k == 5
            mark = lib.slab(0, reach + (0.075 if long else 0.05), 0.040 if long else 0.024, 0.15 if long else 0.10, floor, top, mat)
            mark.matrix_world = place(side * 9.6 * k)
            parts.append(mark)
    parts.append(lib.slab(0, pivot + reach + 0.085, 0.044, 0.17, floor, top, ink))
    zero = lib.engraved("0", 0.24, floor, top, ink)
    zero.location.x, zero.location.y = 0, pivot + reach + 0.255
    # The two signs, big enough to read on a small one.
    signs = [lib.slab(-0.50, -0.06, 0.20, 0.046, floor, top, ink), lib.slab(0.50, -0.06, 0.20, 0.046, floor, top, red), lib.slab(0.50, -0.06, 0.046, 0.20, floor, top, red)]
    parts += [zero] + signs

    # The works: a dark arch with a copper coil in it, a brass bridge held by two screws, and the pivot's red boss.
    brass, copper = old_metal(theme, 0.8, shift=17), old_metal(theme, 0.7, shift=19, kind="copper")
    arch = [(0.33 * math.cos(math.radians(a)), pivot + 0.33 * math.sin(math.radians(a))) for a in range(0, 181, 5)]
    parts += [lib.prism(arch, 0.09, 0.115, lib.plain("#0d0a08", 0.7)),
              lib.band([(x, y + pivot) for x, y in ring(0.235)[:-1]], [(x, y + pivot) for x, y in ring(0.165)[:-1]], 0.11, 0.17, copper),
              lib.slab(0, pivot - 0.015, 1.10, 0.13, 0.11, 0.20, brass, 0.02, 0.015), lib.slab(0, pivot - 0.03, 0.30, 0.20, 0.11, 0.23, brass, 0.03, 0.02)]
    for x in (-0.42, 0.42):
        parts += [lib.disc(0.062, 0.19, 0.245, chrome(theme, 0.8, 26), 0.015, at=(x, pivot - 0.015)), lib.slab(x, pivot - 0.015, 0.10, 0.018, 0.235, 0.249, lib.plain("#0b0908", 0.8))]
    long = reach + 0.045
    needle = lib.prism([(-0.030, -0.10), (0.030, -0.10), (0.012, long), (-0.012, long)], 0.262, 0.280, lib.plain("#1d0f0c", 0.45))
    needle.matrix_world = place(48 - 96 * at)
    boss = lib.disc(0.082, 0.22, 0.315, lib.plain("#c01a12", 0.3, coat=0.5), 0.02, at=(0, pivot))
    parts += [needle, boss, lib.slab(0, pivot, 0.12, 0.022, 0.30, 0.319, lib.plain("#3c0805", 0.7))]

    # The cover across the bottom, with the screw that sets the needle to 0.
    low = [(0.83 * math.cos(math.radians(a)), 0.83 * math.sin(math.radians(a))) for a in range(214, 327, 2)]
    parts += [soften(lib.prism(low, 0.08, 0.36, case)), lib.disc(0.115, 0.34, 0.415, black(theme, 23), 0.025, at=(0, -0.635))]
    slot = lib.slab(0, 0, 0.19, 0.034, 0.40, 0.419, lib.plain("#050403", 0.8))
    slot.matrix_world = Matrix.Translation((0, -0.635, 0)) @ turned(-38)
    # The glass, a little domed.
    dome = lathe([(0, 0.475)] + [(0.81 * k / 8, 0.475 - 0.045 * (k / 8) ** 2) for k in range(1, 9)] + [(0.81, 0.42), (0, 0.42)], lib.glass())
    return parts + [slot, dome]


def neon_bar(theme, at, comp):
    # A neon bar tube standing in a narrow brass mount: the glow climbs from the bottom mark (-1) through the middle
    # one (0) to the top one (1). An odd number of frames has one exactly half lit. It is shown about 150 px tall, so
    # 1 unit here is 75 px there, and the glass is 20 px wide.
    brass, ink = old_metal(theme, 0.95, shift=29), lib.plain("#120c07", 0.7)
    mount = lib.slab(0, 0, 0.70, 2.0, 0.0, 0.12, brass, 0.10, 0.025)
    lib.cut(mount, 0, 0, 0.34, 1.86, 0.035, 1.0, corner=0.12)
    parts = [mount, lib.slab(0, 0, 0.33, 1.85, 0.03, 0.045, lib.plain("#17100c", 0.85), 0.115)]

    # The scale, on both sides of the glass: longer marks at both ends, and the longest, heaviest one in the middle.
    reach = 0.76
    for k in range(9):
        width, thick = (0.145, 0.064) if k == 4 else (0.100, 0.030) if k % 4 == 0 else (0.062, 0.020)
        for side in (-1, 1):
            parts.append(lib.slab(side * (0.190 + width / 2), reach * (k / 4 - 1), width, thick, 0.11, 0.123, ink))

    # Inside the glass: the thin wire, and the glow round it as far as the level.
    radius, height = 0.133, 0.22
    parts.append(lib.disc(0.013, -0.80, 0.82, lib.plain("#b9aa98", 0.35, glow=0.10), axis="Y", at=(0, height)))
    if at > 0:
        top = -reach + 2 * reach * at
        parts.append(lib.disc(0.072, -0.80, top + 0.035, glow_gas(top, "#ff7410", "#d22c00", 1.0), sides=64, axis="Y", at=(0, height)))
        parts.append(lib.disc(0.125, -0.80, top + 0.035, glow_gas(top, "#f04a00", "#c42c00", 0.30), sides=64, axis="Y", at=(0, height)))
        # Its light on the brass beside it.
        for side in (-1, 1):
            for wide, strength in ((0.030, 0.07), (0.075, 0.035)):
                foot = -0.80
                parts.append(lib.slab(side * (0.170 + wide / 2), (foot + top + 0.035) / 2, wide, top + 0.035 - foot, 0.1205, 0.1215,
                                      glow_gas(top, "#ff6a10", "#ff6a10", strength)))

    # The glass, closed by a dome with its sealed tip, and a line of light down one side.
    parts.append(lib.disc(radius, -0.82, 0.80, lib.glass(), sides=96, axis="Y", at=(0, height)))
    bpy.ops.mesh.primitive_uv_sphere_add(segments=64, ring_count=32, radius=radius, location=(0, 0.80, height))
    dome = bpy.context.active_object
    dome.scale = (1, 0.75, 1)
    parts.append(lib.smooth(dome, lib.glass()))
    parts.append(lib.disc(0.026, 0.885, 0.925, lib.glass(), 0.01, axis="Y", at=(0, height)))
    parts.append(lib.slab(-0.082, 0.02, 0.016, 1.50, 0.352, 0.356, veil("#fff4e0", 0.15), 0.008))

    # What holds it: a black base under the glass, and a brass strap over each end.
    parts.append(lib.slab(0, -0.855, 0.300, 0.150, 0.04, 0.37, black(theme, 31), 0.05, 0.035))
    for y, deep in ((-0.79, 0.050), (0.805, 0.050)):
        parts.append(lib.slab(0, y, 0.40, deep, 0.10, 0.385, brass, 0.012, 0.016))
    return parts


def glow_gas(top, core, edge, strength):
    # Lit gas round a wire at x = 0: brightest at its core, deeper at its sides, and fading out over its top.
    n = lib.Nodes("Glow")
    xyz = n.add("ShaderNodeSeparateXYZ", {"Vector": n.add("ShaderNodeNewGeometry").outputs["Position"]})
    away = n.maths("ABSOLUTE", xyz.outputs["X"], 0.0)
    colour = n.blend(n.span(away, 0.038, 0.070), lib.srgb(core), lib.srgb(edge))
    colour = n.blend(n.span(away, 0.008, 0.034), lib.srgb("#ffc45a"), colour)
    y = xyz.outputs["Y"]
    alpha = n.maths("MULTIPLY", n.span(y, top - 0.045, top + 0.035, 1.0, 0.0), strength)
    light = n.add("ShaderNodeEmission", {"Color": colour, "Strength": 1.15}).outputs[0]
    clear = n.add("ShaderNodeBsdfTransparent").outputs["BSDF"]
    mixed = n.add("ShaderNodeMixShader", {0: alpha, 1: clear, 2: light})
    n.add("ShaderNodeOutputMaterial", {"Surface": mixed.outputs["Shader"]})
    return n.mat


def clear_glass():
    # Thinner than lib.glass: what is inside has to read, so it shines only near its sides.
    n = lib.Nodes("Clear glass")
    edge = n.add("ShaderNodeLayerWeight", {"Blend": 0.25}).outputs["Facing"]
    clear = n.add("ShaderNodeBsdfTransparent", {"Color": (0.98, 0.98, 0.97, 1)}).outputs["BSDF"]
    shine = n.add("ShaderNodeBsdfGlossy", {"Color": (0.9, 0.92, 0.95, 1), "Roughness": 0.08}).outputs["BSDF"]
    mixed = n.add("ShaderNodeMixShader", {0: n.maths("MULTIPLY", n.maths("POWER", edge, 3.0), 0.55), 1: clear, 2: shine})
    n.add("ShaderNodeOutputMaterial", {"Surface": mixed.outputs["Shader"]})
    return n.mat


def veil(colour, strength):
    # A faint wash of light that what is behind shows through.
    n = lib.Nodes("Veil")
    light = n.add("ShaderNodeEmission", {"Color": lib.srgb(colour), "Strength": 1.0}).outputs[0]
    clear = n.add("ShaderNodeBsdfTransparent").outputs["BSDF"]
    mixed = n.add("ShaderNodeMixShader", {0: strength, 1: clear, 2: light})
    n.add("ShaderNodeOutputMaterial", {"Surface": mixed.outputs["Shader"]})
    return n.mat


def eye(theme, at, comp):
    # A magic eye seen from the front, in a thin black bezel: a dish of green phosphor round a small black cap, with a
    # wedge of shadow below that closes as the level rises and is just shut at 1.
    ring = lambda r: [(r * math.cos(2 * math.pi * k / 128), r * math.sin(2 * math.pi * k / 128)) for k in range(128)]
    case = black(theme, 41)
    parts = [lathe([(0, 0.02), (0.92, 0.02), (0.92, 0.0), (0, 0.0)], lib.plain("#030604", 0.9)),
             lib.smooth(lib.band(ring(1.0), ring(0.83), 0.0, 0.30, case), None, 0.055),
             lib.smooth(lib.band(ring(0.845), ring(0.80), 0.05, 0.20, old_metal(theme, 0.35, shift=43)), None, 0.012),
             lathe([(0, 0.06), (0.80, 0.06), (0.80, 0.02), (0, 0.02)], phosphor(math.radians(46) * (1 - at)))]
    # The cap over the middle.
    parts.append(lathe(rounded([(0, 0.27), (0.20, 0.26), (0.285, 0.21), (0.31, 0.06), (0, 0.06)], 0.05), dead_black()))
    # The fill lamp is square, and would show as a square in the glass.
    for lamp in bpy.context.scene.objects:
        if lamp.type == "LIGHT" and lamp.data.type == "AREA":
            lamp.visible_glossy = False
    # The glass, a little domed, with the light caught along its top left.
    parts.append(lathe([(0, 0.52)] + [(0.82 * k / 8, 0.52 - 0.22 * (k / 8) ** 2) for k in range(1, 9)] + [(0.82, 0.28), (0, 0.28)], clear_glass()))
    arc = [(r * math.cos(math.radians(a)), r * math.sin(math.radians(a))) for r, way in ((0.73, 1), (0.66, -1))
           for a in list(range(105, 171, 5))[::way]]
    parts.append(lib.prism(arc, 0.525, 0.53, veil("#f4fff6", 0.065)))
    # The lamp's spot is painted, soft: reflected, it is too bright to be anything but solid white.
    parts.append(lib.disc(0.15, 0.531, 0.532, soft_spot("#fffdf2", -0.41, 0.57, 0.15, 0.55), at=(-0.41, 0.57)))
    return parts


def dead_black():
    # Gives nothing back, so the warm light can't turn it brown.
    return lib.Nodes("Black").finish(Base_Color=(0, 0, 0, 1), Roughness=1.0, Specular_IOR_Level=0.0)


def soft_spot(colour, x, y, radius, strength):
    # A patch of light round x, y that fades to nothing at `radius`.
    n = lib.Nodes("Spot")
    xyz = n.add("ShaderNodeSeparateXYZ", {"Vector": n.add("ShaderNodeNewGeometry").outputs["Position"]})
    across, up = n.maths("SUBTRACT", xyz.outputs["X"], x), n.maths("SUBTRACT", xyz.outputs["Y"], y)
    away = n.maths("SQRT", n.maths("ADD", n.maths("MULTIPLY", across, across), n.maths("MULTIPLY", up, up)), 0.0)
    fade = n.maths("POWER", n.span(away, 0.0, radius, 1.0, 0.0), 1.4)
    light = n.add("ShaderNodeEmission", {"Color": lib.srgb(colour), "Strength": 1.0}).outputs[0]
    clear = n.add("ShaderNodeBsdfTransparent").outputs["BSDF"]
    mixed = n.add("ShaderNodeMixShader", {0: n.maths("MULTIPLY", fade, strength), 1: clear, 2: light})
    n.add("ShaderNodeOutputMaterial", {"Surface": mixed.outputs["Shader"]})
    return n.mat


def phosphor(half):
    # Lit phosphor: brightest part way out, blotchy, with the shadow `half` radians to each side of straight down.
    n = lib.Nodes("Phosphor")
    place = n.add("ShaderNodeNewGeometry").outputs["Position"]
    xyz = n.add("ShaderNodeSeparateXYZ", {"Vector": place})
    x, y = xyz.outputs["X"], xyz.outputs["Y"]
    r = n.maths("SQRT", n.maths("ADD", n.maths("MULTIPLY", x, x), n.maths("MULTIPLY", y, y)), 0.0)
    colour = n.ramp(n.span(r, 0.28, 0.80), [(0.0, lib.srgb("#1c6b3a")), (0.30, lib.srgb("#7cf0a0")), (0.62, lib.srgb("#45cc72")), (1.0, lib.srgb("#15572f"))])
    patchy = n.maths("ADD", n.maths("MULTIPLY", n.noise(place, 2.3, 3.0, 0.6), 0.7), n.maths("MULTIPLY", n.noise(place, 13.0, 3.0, 0.6), 0.3))
    glow = n.span(patchy, 0.34, 0.66, 0.70, 1.18)
    if half > 0.001:
        away = n.maths("ABSOLUTE", n.maths("ARCTAN2", x, n.maths("MULTIPLY", y, -1.0)), 0.0)
        soft = min(0.05, half * 0.4)
        dark = n.span(away, half - soft, half + soft * 0.4, 0.045, 1.0)
        # Its edges are a little brighter than the rest.
        edge = n.maths("MULTIPLY", n.span(away, half, half + 0.04), n.span(away, half + 0.04, half + 0.16, 1.0, 0.0))
        glow = n.maths("MULTIPLY", glow, n.maths("ADD", dark, n.maths("MULTIPLY", edge, 0.35)))
    light = n.add("ShaderNodeEmission", {"Color": colour, "Strength": glow}).outputs[0]
    n.add("ShaderNodeOutputMaterial", {"Surface": light})
    return n.mat


def pin(theme, at, comp):
    # A hole in a matrix board, in a brass collar: empty, or with a pin in it, white, amber or red for a little, half
    # or full. The head is as wide as the hole is in every frame, so only what is in it changes.
    number = round(at * (comp["frames"] - 1))
    parts = [lathe(rounded([(0, -0.10), (0.66, -0.10), (0.68, 0.17), (0.80, 0.22), (1.0, 0.10), (1.0, 0.0), (0, -0.20)], 0.06), old_metal(theme, 0.7, shift=53)),
             lib.disc(0.68, -0.02, 0.02, dead_black())]
    if not number:
        return parts
    colour = theme[("dial", "pin_amber", "dial_red")[number - 1]]
    plastic = lib.plain(colour, 0.28, glow=0.12, coat=0.5)
    head = rounded([(0, 0.66), (0.20, 0.65), (0.23, 0.55), (0.34, 0.53), (0.52, 0.50), (0.66, 0.38), (0.66, 0.08), (0, 0.08)], 0.07)
    return parts + [lathe(head, plastic)]


def clear_valve(theme, at, comp):
    # A clear glass valve standing on a black base, seen from the front: its grey plates, and between them a heater
    # that goes from cold to a warm orange. The silvered top and the base are solid, so the crop finds all of it.
    base, silver = black(theme, 61), chrome(theme, 0.55, 63)
    plate, rib = lib.metal("#aeb3b8", 0.42), lib.metal("#d4d7da", 0.3)
    wire, mica = lib.plain("#8d877c", 0.4), lib.plain("#b7aa8c", 0.35, coat=0.4)
    glass = 0.45
    parts = [lib.slab(0, -0.79, 1.08, 0.36, -0.40, 0.40, base, 0.07, 0.06),
             lib.slab(0, -0.595, 0.98, 0.08, -0.38, 0.42, base, 0.03, 0.025),
             lib.slab(0, -0.985, 0.90, 0.06, -0.30, 0.34, old_metal(theme, 0.5, shift=69), 0.02, 0.015)]
    # The works: a glass press, two micas, the plates each side, their rods.
    parts.append(lib.slab(0, -0.50, 0.30, 0.16, -0.08, 0.08, clear_glass(), 0.05, 0.03))
    for y in (-0.33, 0.49):
        parts.append(lib.slab(0, y, 0.74, 0.050, -0.20, 0.20, mica, 0.02, 0.01))
    for x in (-0.195, 0.195):
        parts.append(lib.slab(x, 0.08, 0.200, 0.72, -0.10, 0.10, plate, 0.035, 0.03))
        for dy in (-0.21, -0.07, 0.07, 0.21):
            parts.append(lib.slab(x, 0.08 + dy, 0.150, 0.032, 0.09, 0.125, rib, 0.014, 0.012))
    for x in (-0.32, -0.07, 0.07, 0.32):
        parts.append(lib.disc(0.013, -0.55, 0.60, wire, axis="Y", at=(x, 0.02)))
    # The heater: a hairpin standing in the gap between the plates.
    hot = at ** 1.4
    lit = lib.plain("#ff7a1c", 0.5, glow=2.6 * hot) if at > 0 else lib.plain("#3a302a", 0.45)
    core = lib.plain("#ffb648", 0.5, glow=2.2 * hot) if at > 0 else wire
    parts.append(lib.disc(0.045, -0.24, 0.40, lit, 0.015, axis="Y", at=(0, 0.08)))
    parts.append(lib.disc(0.016, -0.26, 0.44, core, axis="Y", at=(0, 0.135)))
    for x in (-0.028, 0.028):
        parts.append(lib.disc(0.010, -0.48, -0.22, wire, axis="Y", at=(x, 0.08)))
    if at > 0:
        for y in (-0.12, 0.10, 0.30):
            bpy.ops.object.light_add(type="POINT", location=(0, y, 0.20))
            lamp = bpy.context.active_object
            lamp.data.energy = 1.5 * hot
            lamp.data.color = (1.0, 0.36, 0.07)
            lamp.data.shadow_soft_size = 0.06
        # The glow hanging round it.
        parts.append(lib.slab(0, 0.08, 0.17, 0.66, 0.150, 0.152, veil("#ff6a10", 0.20 * hot), 0.08))

    # The envelope: a tube and a dome, the getter's silver inside the top, the sealed tip, light down both sides.
    # Each is turned in one piece about z, from the middle of its crown, then stood up along y. The silver only lines
    # the crown.
    for radius, mat, first, foot in ((glass, clear_glass(), 0, -1.23), (glass * 0.985, silver, 34, None)):
        arc = [math.radians(first + (90 - first) * k / 18) for k in range(19)]
        profile = [(0, radius * 0.72)] + [(radius * math.cos(a), radius * 0.72 * math.sin(a)) for a in reversed(arc)]
        low = radius * 0.72 * math.sin(arc[0])
        if foot is not None:
            profile.append((radius, foot))
            low = foot
        envelope = lathe(profile + [(0, low)], mat)
        envelope.matrix_world = Matrix.Translation((0, 0.66, 0)) @ turned(-90, "X")
        parts.append(envelope)
    parts.append(lib.disc(0.050, 0.96, 1.025, clear_glass(), 0.02, axis="Y"))
    for x, wide, strength in ((-0.35, 0.040, 0.20), (0.37, 0.016, 0.12)):
        parts.append(lib.slab(x, 0.06, wide, 1.08, 0.452, 0.455, veil("#fff4e0", strength), wide / 2))
    # The glass's edge, down both sides and round the shoulder: bright, for a dark panel, with a fine shade outside it
    # for a pale one.
    arch = lambda inset: ([(glass - inset, -0.56)] + [((glass - inset) * math.cos(math.radians(a)), 0.66 + (glass * 0.72 - inset) * math.sin(math.radians(a)))
                          for a in range(0, 181, 5)] + [(inset - glass, -0.56)])
    for outer, inner, mat in ((-0.014, 0.0, veil("#3c4448", 0.55)), (0.0, 0.018, veil("#f6fbff", 0.68))):
        line = arch(outer) + arch(inner)[::-1]
        parts.append(lib.prism(line, 0.462, 0.464, mat))
    # As in the eye: the square fill lamp would show as a square in the glass.
    for lamp in bpy.context.scene.objects:
        if lamp.type == "LIGHT" and lamp.data.type == "AREA":
            lamp.visible_glossy = False
    return parts


# ---- a Eurorack module's parts: clean and new, not aged ----

def studio(scene, sky, sun):
    # A photographer's light in place of the cabin's: white, from the same side, brighter above so that metal is bright.
    nodes = scene.world.node_tree.nodes
    ramp = next(n for n in nodes if n.type == "VALTORGB").color_ramp.elements
    ramp[0].color, ramp[1].color = (0.080, 0.086, 0.096, 1), (1.0, 1.0, 1.02, 1)
    next(n for n in nodes if n.type == "BACKGROUND").inputs["Strength"].default_value = sky
    for lamp in [o for o in scene.objects if o.type == "LIGHT"]:
        lamp.data.color = (1.0, 0.99, 0.97)
        if lamp.data.type == "SUN":
            lamp.data.energy = sun
        else:
            lamp.data.energy = 8


def clean_metal(theme, roughness, spun=False):
    # New metal: one even tone. Spun, it has the fine rings of the lathe, and a fan of light across them.
    n = lib.Nodes("Clean metal")
    values = dict(Base_Color=lib.srgb(theme["silver"]), Metallic=1.0, Roughness=roughness)
    if spun:
        xyz = n.add("ShaderNodeSeparateXYZ", {"Vector": n.add("ShaderNodeTexCoord").outputs["Object"]})
        x, y = xyz.outputs["X"], xyz.outputs["Y"]
        reach = n.maths("SQRT", n.maths("ADD", n.maths("MULTIPLY", x, x), n.maths("MULTIPLY", y, y)), 0.0)
        rings = n.noise(n.add("ShaderNodeCombineXYZ", {"X": reach}).outputs["Vector"], 95.0, 1.0, 0.5)
        values.update(Normal=n.bump(rings, 0.10, 0.006), Anisotropic=0.88, Tangent=n.add("ShaderNodeTangent", direction_type="RADIAL", axis="Z").outputs["Tangent"])
    return n.finish(**values)


def module_knob(theme, at, comp):
    # An encoder's knob in bright aluminium: knurled for the fingers, and a turned top that throws a fan of light.
    # It turns for ever, so nothing on it points. The frames take it round by one of its 60 ridges, and then repeat.
    side, top = clean_metal(theme, 0.32), clean_metal(theme, 0.24, spun=True)
    cap = rounded([(0, 0.93), (0.30, 0.93), (0.315, 0.915), (0.33, 0.93), (0.82, 0.93), (0.90, 0.85), (0.90, 0.70), (0, 0.70)], 0.012)
    parts = [lathe(rounded([(0, 0.10), (0.96, 0.10), (1.0, 0.04), (1.0, 0.0), (0, 0.0)], 0.03), lib.plain("#0a0b0c", 0.5)),
             lib.fluted(0.97, 0.06, 0.80, 0.955, 60, 0.045, side), lathe(cap, top)]
    turn = turned(-6 * at * (comp["frames"] - 1) / comp["frames"])
    for part in parts:
        part.matrix_world = turn
    return parts


def module_pot(theme, at, comp):
    # A pot's knob in ivory: eight finger scoops, a dished top, and a black pointer that runs over its edge.
    ivory, ink = lib.plain(theme["ivory"], 0.34, coat=0.45), lib.plain("#0b0b0c", 0.4)
    outline = lambda size: [(size * r * math.cos(a), size * r * math.sin(a)) for a, r in
                            ((2 * math.pi * k / 320, 0.97 - 0.085 * (0.5 - 0.5 * math.cos(8 * 2 * math.pi * k / 320)) ** 1.5) for k in range(320))]
    grip = lib.smooth(lib.prism(outline(1.0), 0.0, 0.86, ivory), None, 0.07, 5)
    dish = lathe(rounded([(0, 0.845), (0.52, 0.862), (0.66, 0.885), (0.70, 0.86), (0.70, 0.80), (0, 0.80)], 0.03), ivory)
    return [grip, dish, lib.slab(0, 0.55, 0.085, 0.74, 0.70, 0.896, ink, 0.035, 0.012), lib.slab(0, 0.93, 0.085, 0.075, 0.10, 0.83, ink, 0.01)]


def module_push(theme, at, comp):
    # A round push button in a black collar: up, pressed, and lit from inside.
    frame = round(at * (comp["frames"] - 1))
    high, colour = (0.62, 0.34, 0.62)[frame], theme[comp["colour"]]
    cap = lib.plain(colour, 0.45, glow=1.7, coat=0.12) if frame == 2 else lib.plain(colour, 0.30, coat=0.6)
    top = rounded([(0, high), (0.55, high - 0.012), (0.76, high - 0.05), (0.83, high - 0.16), (0.83, 0.04), (0, 0.04)], 0.09)
    collar = rounded([(0, -0.02), (0.87, -0.02), (0.87, 0.17), (0.94, 0.19), (1.0, 0.13), (1.0, 0.0), (1.0, -0.06), (0, -0.06)], 0.04)
    return [lathe(collar, lib.plain("#0b0c0e", 0.38, coat=0.35)), lathe(top, cap)]


def module_jack(theme, at, comp):
    # A 3.5 mm jack: a six-sided nut, the threaded barrel, a black mouth with a glint of the contact. The second frame
    # has a cable in it.
    nut = []   # its corners, and points along its sides to match the round hole's
    for a in range(0, 360, 4):
        reach = 0.995 * math.cos(math.radians(30)) / math.cos(math.radians(a % 60 - 30))
        nut.append((reach * math.cos(math.radians(a + 15)), reach * math.sin(math.radians(a + 15))))
    circle = lambda size, start=0: [(size * math.cos(math.radians(a + start)), size * math.sin(math.radians(a + start))) for a in range(0, 360, 4)]
    bright, dull = clean_metal(theme, 0.20), clean_metal(theme, 0.30)
    ring = rounded([(0, -0.55), (0.40, -0.55), (0.40, 0.44), (0.47, 0.50), (0.60, 0.50), (0.655, 0.44), (0.655, -0.60), (0, -0.60)], 0.02)
    parts = [lib.smooth(lib.band(nut, circle(0.64, 15), 0.0, 0.26, dull), None, 0.035), lathe(ring, bright),
             lib.disc(0.41, -0.58, -0.40, lib.plain("#020203", 0.8)), lib.slab(0.24, 0, 0.10, 0.20, -0.45, -0.20, bright, 0.02)]
    for height in (0.29, 0.35, 0.41):   # the thread
        parts.append(lib.smooth(lib.band(circle(0.685), circle(0.62), height - 0.017, height + 0.017, bright), None, 0.008, 2))
    if at > 0.5:
        rubber = lib.plain(theme[comp["colour"]], 0.42, coat=0.25)
        parts += [lathe(rounded([(0, 1.55), (0.30, 1.55), (0.36, 1.45), (0.56, 1.30), (0.62, 1.10), (0.62, 0.50), (0, 0.50)], 0.08), rubber),
                  lathe(rounded([(0, 1.575), (0.17, 1.575), (0.20, 1.54), (0.20, 1.50), (0, 1.50)], 0.02), lib.plain("#0a0a0b", 0.5))]
    return parts


def module_light(theme, at, comp):
    # A 3 mm lamp, off and on.
    lit = at > 0.5
    lens = lib.plain(theme[comp["colour"]], 0.18, glow=1.15) if lit else lib.plain("#4a3608", 0.12, coat=0.9)
    dome = [(math.sin(math.radians(a)) * 0.80, 0.10 + 0.55 * math.cos(math.radians(a))) for a in range(0, 91, 6)]
    parts = [lathe(rounded([(0, 0.12), (0.93, 0.12), (1.0, 0.05), (1.0, 0.0), (0, 0.0)], 0.03), lib.plain("#08090a", 0.45)),
             lathe([(0, dome[0][1])] + dome[1:] + [(0, 0.10)], lens)]
    if lit:
        parts.append(lib.disc(0.34, 0.60, 0.662, lib.plain("#ffe9a8", 0.3, glow=1.6), top_radius=0.12))
    return parts


# ---- a window's background ----

def powder(theme, colour):
    # Matt powder coat, new: a fine even grain and nothing else, so white print on it is as clear as can be.
    n = lib.Nodes("Powder")
    place = n.add("ShaderNodeNewGeometry").outputs["Position"]
    normal = n.add("ShaderNodeBevel", {"Radius": 0.02}, samples=8).outputs["Normal"]
    grain = n.noise(place, 55.0, 3.0, 0.6)
    return n.finish(Base_Color=lib.srgb(theme[colour]), Roughness=n.span(grain, 0.35, 0.65, 0.50, 0.62), Specular_IOR_Level=0.12,
                    Normal=n.bump(grain, 0.10, 0.006, normal))


def anodised(theme, colour):
    # Dark aluminium, finely brushed along X and dyed.
    n = lib.Nodes("Anodised")
    place = n.add("ShaderNodeNewGeometry").outputs["Position"]
    normal = n.add("ShaderNodeBevel", {"Radius": 0.03}, samples=8).outputs["Normal"]
    fine = n.noise(n.stretch(place, (0.30, 95, 1)), 1.0, 5.0, 0.7)
    broad = n.noise(n.stretch(place, (0.10, 9, 1)), 1.0, 3.0, 0.5)
    grain = n.maths("ADD", n.maths("MULTIPLY", fine, 0.7), n.maths("MULTIPLY", broad, 0.3))
    tone = n.blend(1.0, lib.srgb(theme[colour]), n.ramp(grain, [(0.34, (0.80, 0.80, 0.80, 1)), (0.66, (1.18, 1.18, 1.18, 1))]), "MULTIPLY")
    return n.finish(Base_Color=tone, Metallic=0.85, Roughness=n.span(grain, 0.35, 0.65, 0.46, 0.36), Normal=n.bump(grain, 0.10, 0.006, normal))


def inlay(points, width, bottom, top, mat):
    # A line of even width along some points, inlaid.
    left, right = [], []
    for k, (x, y) in enumerate(points):
        (ax, ay), (bx, by) = points[max(0, k - 1)], points[min(len(points) - 1, k + 1)]
        length = math.hypot(bx - ax, by - ay)
        nx, ny = -(by - ay) / length * width / 2, (bx - ax) / length * width / 2
        left.append((x + nx, y + ny))
        right.append((x - nx, y - ny))
    count = len(points)
    verts = [(x, y, z) for z in (bottom, top) for x, y in left + right]
    faces = []
    for i in range(count - 1):
        a, b, c, d = i, i + 1, count + i + 1, count + i   # left, left, right, right
        up = 2 * count
        faces += [(up + d, up + c, up + b, up + a), (a, b, b + up, a + up), (c, d, d + up, c + up)]
    mesh = bpy.data.meshes.new("Line")
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    obj = bpy.data.objects.new("Line", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    return obj


def flowing_line(start, stop, aside=0.0, steps=48):
    # An S from one place down to another, upright at both ends, or beside it by `aside`.
    points = []
    for k in range(steps + 1):
        t = k / steps
        ease = t * t * t * (t * (6 * t - 15) + 10)
        points.append((start[0] + (stop[0] - start[0]) * ease, start[1] + (stop[1] - start[1]) * t))
    if not aside:
        return points
    moved = []
    for k, (x, y) in enumerate(points):
        (ax, ay), (bx, by) = points[max(0, k - 1)], points[min(steps, k + 1)]
        length = math.hypot(bx - ax, by - ay)
        moved.append((x - (by - ay) / length * aside, y + (bx - ax) / length * aside))
    return moved


def filleted(corners, aside=0.0, closed=False):
    # A path through (x, y, radius) corners, moved over to its left by `aside`. Every curve keeps its centre, so lines
    # beside each other stay the same distance apart all the way round. A radius of 0 is a sharp corner.
    count = len(corners)
    sides = []
    for k in range(count if closed else count - 1):
        (ax, ay, _), (bx, by, _) = corners[k], corners[(k + 1) % count]
        length = math.hypot(bx - ax, by - ay)
        sides.append(((bx - ax) / length, (by - ay) / length))
    points = []
    for k, (x, y, radius) in enumerate(corners):
        if not closed and k in (0, count - 1):
            ux, uy = sides[0 if k == 0 else -1]
            points.append((x - uy * aside, y + ux * aside))
            continue
        (ux, uy), (vx, vy) = sides[k - 1], sides[k]
        bend = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
        reach = math.tan(abs(bend) / 2)
        way = 1 if bend > 0 else -1
        if radius <= 0:
            points.append((x - uy * aside - ux * aside * reach * way, y + ux * aside - uy * aside * reach * way))
            continue
        sx, sy = x - ux * radius * reach, y - uy * radius * reach
        cx, cy = sx - uy * radius * way, sy + ux * radius * way
        start, size = math.atan2(sy - cy, sx - cx), radius - aside * way
        steps = max(4, round(abs(bend) / math.radians(5)))
        points += [(cx + size * math.cos(start + bend * i / steps), cy + size * math.sin(start + bend * i / steps)) for i in range(steps + 1)]
    return points + points[:1] if closed else points


def four_line(text, width, height, gap):
    # A name in letters drawn for it: every stroke is four lines side by side, one for each head. Returns the lines'
    # points, centred, and how thick to draw them. It knows the letters it has needed so far.
    pitch = height * 0.069
    half = pitch * 1.86   # half a stroke
    left, right, low, high, mid = half, width - half, half, height - half, height * 0.5
    all_four, two = (-1.5, -0.5, 0.5, 1.5), (-0.5, 0.5)
    turn, bowl = height * 0.19, (high - height * 0.5) / 2
    bar = lambda y, to: ([(2 * half + pitch * 0.35, y, 0), (to, y, 0)], two, False)
    letters = {
        "F": [([(left, 0, 0), (left, high, turn), (width, high, 0)], all_four, False), bar(mid, width * 0.88)],
        "O": [([(left, low, turn * 1.4), (left, high, turn * 1.4), (right, high, turn * 1.4), (right, low, turn * 1.4)], all_four, True)],
        "R": [([(left, 0, 0), (left, high, turn), (right, high, bowl), (right, high - 2 * bowl, bowl), (2 * half + pitch * 0.35, high - 2 * bowl, 0)], all_four, False)],
        "E": [([(width, high, 0), (left, high, turn), (left, low, turn), (width, low, 0)], all_four, False), bar(mid, width * 0.88)],
        "H": [([(left, 0, 0), (left, height, 0)], all_four, False), ([(right, 0, 0), (right, height, 0)], all_four, False), bar(mid, width - 2 * half - pitch * 0.35)],
        "A": [([(left, 0, 0), (left, high, turn * 1.4), (right, high, turn * 1.4), (right, 0, 0)], all_four, False), bar(height * 0.36, width - 2 * half - pitch * 0.35)],
        "N": [([(left, 0, 0), (left, high, pitch * 1.9), (right, high, turn * 1.4), (right, 0, 0)], all_four, False)],
        "U": [([(left, height, 0), (left, low, turn * 1.4), (right, low, turn * 1.4), (right, height, 0)], all_four, False)],
        "D": [([(left, low, pitch * 1.9), (left, high, pitch * 1.9), (right, high, turn * 1.4), (right, low, turn * 1.4)], all_four, True)],
    }
    made, x0 = [], -(len(text) * width + (len(text) - 1) * gap) / 2
    for k, letter in enumerate(text):
        x = x0 + k * (width + gap)
        for corners, lines, closed in letters[letter]:
            made += [[(px + x, py - height / 2) for px, py in filleted(corners, n * pitch, closed)] for n in lines]
        if letter == "R":   # its leg, cut level at the bottom and under the bowl
            top = high - 2 * bowl - half - pitch * 0.35
            for n in all_four:
                start, stop = width * 0.50 + n * pitch * 1.18, right + n * pitch * 1.18
                made.append([(x + start, top - height / 2), (x + stop, -height / 2)])
    return made, pitch * 0.60


def build_front(front, plan, theme):
    # Everything in a window that never moves, one unit to 100 window pixels, and the shadows of what does.
    w, h = front["width"] / 100, front["height"] / 100
    at = lambda x, y: (x / 100 - w / 2, h / 2 - y / 100)
    middle = lambda left, top, width, height: at(left + width / 2, top + height / 2) + (width / 100, height / 100)
    case, coat = anodised(theme, "graphite"), powder(theme, "panel_black")
    ink, trace, faint = lib.plain(theme["print"], 0.5, glow=0.55), lib.plain(theme["ice"], 0.4, glow=0.75), lib.plain(theme["ice"], 0.5, glow=0.16)
    desk, face = 0.50, 0.66   # how high the case and the module stand

    body = lib.slab(0, 0, w + 0.6, h + 0.6, 0.0, desk, case)
    x, y, mw, mh = middle(*front["module"])
    lib.cut(body, x, y, mw + 0.05, mh + 0.05, 0.20, 1.0, corner=0.05)   # it sits in the case, with a dark gap round it
    lib.slab(x, y, mw + 0.2, mh + 0.2, 0.10, 0.22, lib.plain("#030304", 0.9))
    plate = lib.slab(x, y, mw, mh, 0.22, face, coat, 0.035, 0.020)
    metal = clean_metal(theme, 0.28)
    for k, (sx, sy) in enumerate(front["screws"]):
        px, py = at(sx, sy)
        lib.cut(plate, px, py, 0.27, 0.14, 0.0, 1.0, corner=0.069)
        lib.disc(0.115, 0.40, face + 0.03, metal, 0.025, sides=64, at=(px, py))
        six = [(px + 0.052 * math.cos(math.radians(a + 17 * k)), py + 0.052 * math.sin(math.radians(a + 17 * k))) for a in range(0, 360, 60)]
        lib.prism(six, face + 0.02, face + 0.033, lib.plain("#050506", 0.8))

    # The screens: a hole with a lit floor, so that the frame round it catches their light. The window draws over the floor.
    for screen in front["screens"]:
        px, py, sw, sh = middle(*screen["box"])
        rim, base = screen["rim"] / 100, face if screen["on"] == "module" else desk
        lib.cut(plate if screen["on"] == "module" else body, px, py, sw + rim, sh + rim, 0.12, 1.0, corner=0.04)
        frame = lib.slab(px, py, sw + 2 * rim, sh + 2 * rim, base - 0.22, base + 0.07, lib.plain("#07080a", 0.30, coat=0.5), 0.05, 0.022)
        lib.cut(frame, px, py, sw + 0.02, sh + 0.02, -1.0, 2.0, corner=0.012)
        lib.slab(px, py, sw + 0.1, sh + 0.1, base - 0.24, base - 0.12, lib.plain(theme["ice"], 0.5, glow=screen["glow"]))
    # Shallow trays in the case, for the window's own boxes and words.
    for tray in front["trays"]:
        px, py, tw, th = middle(*tray)
        lib.cut(body, px, py, tw, th, desk - 0.07, 1.0, corner=0.08)
        lib.slab(px, py, tw + 0.1, th + 0.1, 0.05, desk - 0.065, powder(theme, "tray"))

    for bent in front["lines"]:
        start, stop = at(*bent["from"]), at(*bent["to"])
        for aside, wide, mat in ((0.0, 0.024, trace), (0.062, 0.008, faint), (-0.062, 0.008, faint)):
            inlay(flowing_line(start, stop, aside), wide, face - 0.02, face + 0.003, mat)
    for name in front.get("names", []):
        nx, ny = at(*name["at"])
        lines, thick = four_line(name["text"], name["width"] / 100, name["height"] / 100, name["gap"] / 100)
        for points in lines:
            inlay([(px + nx, py + ny) for px, py in points], thick, face - 0.02, face + 0.004, ink)
    for words in front["words"]:
        written = lib.engraved(words["text"], words["size"] / 100, face - 0.02, face + 0.004, ink)
        written.data.space_character = words.get("spacing", 1.0)
        written.location.x, written.location.y = at(*words["at"])

    for flat in (body, plate):   # smoothing would smear the light between the holes in them
        for side in flat.data.polygons:
            side.use_smooth = False
        flat.modifiers.remove(flat.modifiers["Normals"])

    # What moves: here only for its shadow, which stays put when it turns.
    kinds = {p["id"]: p for p in plan["parts"]}
    for thing in front["controls"]:
        comp = kinds[thing["part"]]
        made = PARTS[comp["type"]](theme, 0.0, comp)
        bpy.context.view_layer.update()
        size = thing["size"] / 200
        place = Matrix.Translation(at(*thing["at"]) + (face,)) @ Matrix.Diagonal((size, size, size, 1.0))
        for part in made:
            part.matrix_world = place @ part.matrix_world
            part.visible_camera = False


def render_front(scene, path, plan, theme, force):
    front = json.load(open(path))
    folder = os.path.dirname(os.path.abspath(path))
    picture, scale = os.path.join(folder, "front.jpg"), front["scale"]
    used = sorted({c["part"] for c in front["controls"]})
    kinds = {p["id"]: p for p in plan["parts"]}
    parts = [recipe(PARTS[kinds[k]["type"]], kinds[k], theme) for k in used]
    same, done = lib.up_to_date("front_" + os.path.basename(os.path.dirname(folder)), [front, parts, recipe(studio, {}, theme)], recipe(build_front, front, theme), picture, force)
    if same:
        print("[kept]", picture)
    else:
        w, h = front["width"] / 100, front["height"] / 100
        lib.new_scene(scene, max(w, h), fill=False)
        studio(scene, 0.8, 2.6)
        build_front(front, plan, theme["palette"])
        scene.render.resolution_x, scene.render.resolution_y = front["width"] * scale, front["height"] * scale
        image = scene.render.image_settings
        image.file_format, image.color_mode, image.quality = "JPEG", "RGB", 94
        scene.render.filepath = picture
        bpy.ops.render.render(write_still=True)
        image.file_format, image.color_mode = "PNG", "RGBA"
        done()
        print("[built]", picture)
    for k in used:
        strip = os.path.join(OUT, k + "_strip.png")
        if os.path.exists(strip):
            shutil.copy(strip, folder)
            print("[copied]", os.path.basename(strip))
        else:
            print("[missing]", strip, "render it with --new first")


PARTS = {"vintage_screw": screw, "vintage_knob": knob, "vintage_dial": dial, "vintage_button": button, "vintage_rocker": rocker,
         "vintage_slide": slide,
         "vintage_knob_spun": knob_spun, "vintage_knob_scallop": knob_scallop, "vintage_knob_split": knob_split,
         "vintage_knob_bar": knob_bar, "vintage_dial_black": dial_black, "vintage_knob_amp": knob_amp,
         "vintage_knob_mini": knob_mini, "vintage_socket": socket, "vintage_toggle": toggle,
         "vintage_meter": meter, "vintage_neon_bar": neon_bar, "vintage_eye": eye, "vintage_pin": pin, "vintage_valve": clear_valve,
         "module_knob": module_knob, "module_pot": module_pot, "module_push": module_push, "module_jack": module_jack, "module_light": module_light}
TURNS = tuple(kind for kind in PARTS if kind.startswith("vintage_knob")) + ("module_pot",)   # module_knob turns itself, all the way round
ROUND = TURNS + ("vintage_screw", "vintage_dial", "vintage_dial_black", "vintage_socket", "vintage_eye", "vintage_pin", "module_knob", "module_push", "module_jack", "module_light")
# Cropped to one unit each way, not to what the first frame fills.
WHOLE = ROUND + ("vintage_toggle", "vintage_meter")


# ---- pictures ----

def recipe(make, plan, theme):
    # Only what this picture is made from: the functions `make` uses, and the colours they or its plan name. So adding
    # a part, or changing another one, doesn't render this one again.
    source = open(os.path.abspath(__file__)).read()
    written = {f.name: f for f in ast.parse(source).body if isinstance(f, ast.FunctionDef)}
    used, words, todo = {}, {v for v in plan.values() if isinstance(v, str)}, [make.__name__]
    while todo:
        name = todo.pop()
        if name in used:
            continue
        used[name] = ast.get_source_segment(source, written[name])
        for node in ast.walk(written[name]):
            if isinstance(node, ast.Name) and node.id in written:
                todo.append(node.id)
            elif isinstance(node, ast.Constant) and isinstance(node.value, str):
                words.add(node.value)
    code = hashlib.sha256(json.dumps(used, sort_keys=True).encode()).hexdigest()
    return {"render": theme["render"], "palette": {k: v for k, v in theme["palette"].items() if k in words}, "script": code}


def render_part(scene, comp, theme, force):
    # build_library.py's own strips, with this set's shapes.
    make, whole = PARTS[comp["type"]], theme
    theme = recipe(make, comp, theme)
    lib.CONTROLS[comp["type"]] = lambda colours, at: make(colours, at, comp)
    if comp["type"] in TURNS and comp["type"] not in lib.TURNS:
        lib.TURNS += (comp["type"],)
    cabin = lib.new_scene
    if comp["type"].startswith("module_"):   # the same scene, in the studio's light
        theme["studio"] = recipe(studio, {}, whole)["script"]

        def lit(*args, **settings):
            cabin(*args, **settings)
            studio(scene, 1.35, 1.6)
        lib.new_scene = lit
    lib.render_strip(scene, comp, theme, OUT, force)
    lib.new_scene = cabin


def render_surface(scene, piece, theme, force):
    # A flat piece of enamel or metal, lit as the walnut boards are.
    metal = piece.get("finish") == "brushed"
    theme = recipe(brushed if metal else enamel, piece, theme)
    picture = os.path.join(OUT, piece["id"] + ".jpg")
    same, done = lib.up_to_date(piece["id"], piece, theme, picture, force)
    if same:
        print("[kept]", picture)
        return
    scale = int(theme["render"]["faceplate_scale"])
    w, h, (x, y) = piece["width"] / 100, piece["height"] / 100, piece["at"]
    lib.new_scene(scene, max(w, h), sun=2.75, sky=0.55, fill=False)
    scene.camera.location = (x, y, 20)
    lib.slab(x, y, w + 1, h + 1, 0, 0.50, brushed(theme["palette"], piece["colour"]) if metal
             else enamel(theme["palette"], piece["colour"], piece["chips"], piece["grime"]))
    scene.render.resolution_x, scene.render.resolution_y = piece["width"] * scale, piece["height"] * scale
    image = scene.render.image_settings
    image.file_format, image.color_mode, image.quality = "JPEG", "RGB", 90
    scene.render.filepath = picture
    bpy.ops.render.render(write_still=True)
    image.file_format, image.color_mode = "PNG", "RGBA"
    done()
    print("[built]", picture)


def write_crops(parts):
    # Adds this set to what lab.js knows. Its files are beside this one, so from page/parts/ they are two folders up.
    page = {}
    for p in parts:
        picture = os.path.join(OUT, p["id"] + "_strip.png")
        if not os.path.exists(picture):
            continue
        # A round part is one unit in radius, whichever way its pointer is.
        edge = round((1 - 2 / lib.TILE_UNITS) / 2, 4)
        crop = [edge, edge, round(1 - 2 * edge, 4), round(1 - 2 * edge, 4)] if p["type"] in WHOLE else lib.solid_part(picture, p["tile"])
        page[p["id"]] = {"file": "../../vintage/" + p["id"] + "_strip.png", "frames": p["frames"], "part": crop, "round": p["type"] in ROUND}
    with open(os.path.join(OUT, "strips.js"), "w") as f:
        f.write("// Generated by vintage.py. Do not edit.\nObject.assign(window.RUMINATION_STRIPS, " + json.dumps(page) + ");\n")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    p = argparse.ArgumentParser()
    p.add_argument("--all", action="store_true")
    p.add_argument("--new", action="store_true")
    p.add_argument("--only", default="")
    p.add_argument("--front", default="")
    p.add_argument("--set", default="")
    p.add_argument("--force", action="store_true")
    p.add_argument("--samples", type=int, default=0)
    args = p.parse_args(argv)
    theme, plan = (json.load(open(os.path.join(HERE, name))) for name in ("theme.json", "vintage.json"))
    known = [piece["id"] for piece in plan["parts"] + plan["surfaces"]]
    if not (args.all or args.new or args.front or args.set) and args.only not in known:
        p.error("say what to render: --all, --new, --front with a front.json, or --only with one of " + ", ".join(known))
    theme["palette"].update(plan["palette"])
    if args.samples:
        theme["render"]["samples"] = args.samples
    os.makedirs(os.path.join(HERE, ".cache"), exist_ok=True)
    os.makedirs(OUT, exist_ok=True)
    scene = bpy.context.scene
    lib.configure(scene, theme["render"])
    asked = lambda piece, ending: args.all or args.only == piece["id"] or (args.set and piece["id"].startswith(args.set + "_")) or (args.new and not os.path.exists(os.path.join(OUT, piece["id"] + ending)))
    for comp in plan["parts"]:
        if asked(comp, "_strip.png"):
            render_part(scene, comp, theme, args.force)
    for piece in plan["surfaces"]:
        if asked(piece, ".jpg"):
            render_surface(scene, piece, theme, args.force)
    write_crops(plan["parts"])
    if args.front:
        render_front(scene, args.front, plan, theme, args.force)


if __name__ == "__main__":
    main()
