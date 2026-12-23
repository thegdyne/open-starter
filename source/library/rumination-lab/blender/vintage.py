# Renders the vintage set with Blender: burgundy Bakelite, tarnished brass and chipped enamel, after 1950s tape
# recorders. The parts, colours and wear are in vintage.json. From the top of the repo:
#
#   blender --background --python-exit-code 1 --python source/library/rumination-lab/blender/vintage.py -- --all
#
#   --only <id> renders one part or surface, --samples 32 is a quick look, --force renders what is unchanged too.
#
# It is apart from build_library.py because that re-renders every picture when its script or theme.json changes. It
# borrows that script's light, so the two sets sit together. Pictures go in vintage/, not page/, because every plugin
# carries all of page/. vintage/gallery.html shows them.
import argparse, hashlib, json, math, os, sys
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


def bakelite(theme, colour="burgundy", shift=0.0):
    # Moulded and polished once: a faint marbling, dull where fingers have been, dust in the corners.
    n = lib.Nodes("Bakelite")
    normal, corner, crevice = surface(n, 0.035, 0.22)
    place = local(n, shift)
    marble = n.noise(place, 2.6, 6.0, 0.62)
    base = n.blend(1.0, lib.srgb(theme[colour]), n.ramp(marble, [(0.30, (0.62, 0.55, 0.55, 1)), (0.52, (1, 1, 1, 1)), (0.72, (1.45, 1.30, 1.25, 1))]), "MULTIPLY")
    rubbed = n.noise(place, 5.5, 5.0, 0.6)
    lines = n.maths("MAXIMUM", hairlines(n, place, 28), hairlines(n, place, -51))
    base = n.blend(n.maths("MULTIPLY", corner, 0.30), base, lib.srgb("#8a4a4c"))
    dust = n.maths("MULTIPLY", crevice, n.span(n.noise(place, 9.0, 4.0), 0.32, 0.62, 0.25, 0.75))
    base = n.blend(dust, base, lib.srgb("#5a4634"))
    rough = n.maths("ADD", n.span(rubbed, 0.35, 0.68, 0.17, 0.40), n.maths("ADD", n.maths("MULTIPLY", lines, 0.14), n.maths("MULTIPLY", dust, 0.4)))
    bumps = n.maths("SUBTRACT", n.maths("MULTIPLY", n.noise(place, 34.0, 3.0), 0.5), n.maths("MULTIPLY", lines, 0.5))
    return n.finish(Base_Color=base, Roughness=rough, Coat_Weight=n.span(dust, 0.0, 0.5, 0.55, 0.0), Coat_Roughness=0.09,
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


PARTS = {"vintage_screw": screw, "vintage_knob": knob, "vintage_dial": dial, "vintage_button": button, "vintage_rocker": rocker,
         "vintage_slide": slide}
ROUND = ("vintage_screw", "vintage_knob", "vintage_dial")


# ---- pictures ----

def render_part(scene, comp, theme, force):
    # build_library.py's own strips, with this set's shapes.
    make = PARTS[comp["type"]]
    lib.CONTROLS[comp["type"]] = lambda colours, at: make(colours, at, comp)
    if comp["type"] == "vintage_knob" and comp["type"] not in lib.TURNS:
        lib.TURNS += (comp["type"],)
    lib.render_strip(scene, comp, theme, OUT, force)


def render_surface(scene, piece, theme, force):
    # A flat piece of enamel, lit as the walnut boards are.
    picture = os.path.join(OUT, piece["id"] + ".jpg")
    same, done = lib.up_to_date(piece["id"], piece, theme, picture, force)
    if same:
        print("[kept]", picture)
        return
    scale = int(theme["render"]["faceplate_scale"])
    w, h, (x, y) = piece["width"] / 100, piece["height"] / 100, piece["at"]
    lib.new_scene(scene, max(w, h), sun=2.75, sky=0.55, fill=False)
    scene.camera.location = (x, y, 20)
    lib.slab(x, y, w + 1, h + 1, 0, 0.50, enamel(theme["palette"], piece["colour"], piece["chips"], piece["grime"]))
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
        crop = [edge, edge, round(1 - 2 * edge, 4), round(1 - 2 * edge, 4)] if p["type"] in ROUND else lib.solid_part(picture, p["tile"])
        page[p["id"]] = {"file": "../../vintage/" + p["id"] + "_strip.png", "frames": p["frames"], "part": crop, "round": p["type"] in ROUND}
    with open(os.path.join(OUT, "strips.js"), "w") as f:
        f.write("// Generated by vintage.py. Do not edit.\nObject.assign(window.RUMINATION_STRIPS, " + json.dumps(page) + ");\n")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    p = argparse.ArgumentParser()
    p.add_argument("--all", action="store_true")
    p.add_argument("--only", default="")
    p.add_argument("--force", action="store_true")
    p.add_argument("--samples", type=int, default=0)
    args = p.parse_args(argv)
    theme, plan = (json.load(open(os.path.join(HERE, name))) for name in ("theme.json", "vintage.json"))
    known = [piece["id"] for piece in plan["parts"] + plan["surfaces"]]
    if not args.all and args.only not in known:
        p.error("say what to render: --all, or --only with one of " + ", ".join(known))
    theme["palette"].update(plan["palette"])
    if args.samples:
        theme["render"]["samples"] = args.samples
    # Part of what a picture is made from, so changing this script renders it again.
    theme["script"] = hashlib.sha256(open(os.path.abspath(__file__), "rb").read()).hexdigest()
    os.makedirs(os.path.join(HERE, ".cache"), exist_ok=True)
    os.makedirs(OUT, exist_ok=True)
    scene = bpy.context.scene
    lib.configure(scene, theme["render"])
    for comp in plan["parts"]:
        if args.all or args.only == comp["id"]:
            render_part(scene, comp, theme, args.force)
    for piece in plan["surfaces"]:
        if args.all or args.only == piece["id"]:
            render_surface(scene, piece, theme, args.force)
    write_crops(plan["parts"])


if __name__ == "__main__":
    main()
