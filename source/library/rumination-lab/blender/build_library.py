# Renders the Rumination Lab's pictures with Blender. The colours are in theme.json, as the
# screen should show them. From the top of the repo:
#
#   A pedal's panel, from its panel.json (sizes and boxes, in page pixels), into its ui/assets/:
#     blender --background --python-exit-code 1 --python source/library/rumination-lab/blender/build_library.py -- --panel source/capsules/<name>/panel.json
#
#   The parts every pedal shares (parts.json), into page/parts/, with the crops the page uses:
#     the same, with --parts (or --only <id> for one of them)
#
#   The walnut that sketches and parts.html are drawn on (WOOD below), into sketch/:
#     the same, with --wood
#
# What hasn't changed since this machine last rendered it is kept, unless --force.
import argparse, hashlib, json, math, os, sys
import bpy
import numpy as np
from mathutils import Matrix

HERE = os.path.dirname(os.path.abspath(__file__))
PARTS = os.path.join(HERE, "..", "page", "parts")
SKETCH = os.path.join(HERE, "..", "sketch")
TILE_UNITS = 2.2   # what a tile shows, side to side
# The wood for sketch.css, in page pixels. Each is cut from its own place in the walnut, so no grain repeats.
WOOD = [
    {"id": "walnut_board", "colours": "walnut", "width": 1400, "height": 1400, "at": [0, 0], "upright": False},
    {"id": "walnut_well", "colours": "walnut_well", "width": 1000, "height": 600, "at": [0, 23], "upright": False},
    {"id": "walnut_cheek_left", "colours": "walnut_cheek", "width": 26, "height": 1400, "at": [-31, 0], "upright": True},
    {"id": "walnut_cheek_right", "colours": "walnut_cheek", "width": 26, "height": 1400, "at": [37, 0], "upright": True},
]


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    p = argparse.ArgumentParser()
    p.add_argument("--panel", default="")
    p.add_argument("--parts", action="store_true")
    p.add_argument("--only", default="")
    p.add_argument("--wood", action="store_true")
    p.add_argument("--force", action="store_true")
    p.add_argument("--samples", type=int, default=0)
    args = p.parse_args(argv)
    if not (args.panel or args.parts or args.only or args.wood):
        p.error("say what to render: --panel <panel.json>, --parts, --only <id> or --wood")
    return args


# ---- scene ----

def use_gpu(scene):
    # Metal on a Mac, whatever else there is elsewhere, or the processor.
    try:
        prefs = bpy.context.preferences.addons["cycles"].preferences
        for kind in ("METAL", "OPTIX", "CUDA", "HIP"):
            try:
                prefs.compute_device_type = kind
            except TypeError:
                continue
            prefs.get_devices()
            if any(d.type == kind for d in prefs.devices):
                for d in prefs.devices:
                    d.use = d.type == kind
                scene.cycles.device = "GPU"
                return kind
    except (KeyError, AttributeError):
        pass
    scene.cycles.device = "CPU"
    return "CPU"


def configure(scene, render):
    scene.render.engine = "CYCLES"
    print("[render] on", use_gpu(scene))
    scene.cycles.samples = int(render["samples"])
    scene.cycles.use_denoising = bool(render["denoise"])
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.resolution_percentage = 100
    scene.view_settings.view_transform = render["view_transform"]


def new_scene(scene, ortho, sun=2.5, sky=0.5, fill=True):
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)

    world = scene.world or bpy.data.worlds.new("World")
    scene.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    # A dim room: warm and brighter towards the top left, so metal has something to reflect.
    out = nt.nodes.new("ShaderNodeOutputWorld")
    bg = nt.nodes.new("ShaderNodeBackground")
    bg.inputs["Strength"].default_value = sky
    where = nt.nodes.new("ShaderNodeTexCoord")
    lean = nt.nodes.new("ShaderNodeVectorMath")
    lean.operation = "DOT_PRODUCT"
    lean.inputs[1].default_value = (-0.55, 0.6, 0.58)
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.1
    ramp.color_ramp.elements[0].color = (0.10, 0.085, 0.07, 1)
    ramp.color_ramp.elements[1].position = 0.95
    ramp.color_ramp.elements[1].color = (1.0, 0.88, 0.70, 1)
    nt.links.new(where.outputs["Generated"], lean.inputs[0])
    nt.links.new(lean.outputs["Value"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], bg.inputs["Color"])
    nt.links.new(bg.outputs["Background"], out.inputs["Surface"])

    bpy.ops.object.camera_add(location=(0, 0, 20))
    cam = bpy.context.active_object
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = ortho
    scene.camera = cam

    # One warm lamp, up and to the left, as the page's own shadows have it.
    bpy.ops.object.light_add(type="SUN", rotation=(math.radians(-38), math.radians(-34), 0))
    lamp = bpy.context.active_object
    lamp.data.energy = sun
    lamp.data.angle = math.radians(9)
    lamp.data.color = (1.0, 0.93, 0.82)
    if fill:
        bpy.ops.object.light_add(type="AREA", location=(2.4, -2.6, 3.0))
        soft = bpy.context.active_object
        soft.data.energy = 26
        soft.data.size = 1.2
        soft.data.color = (1.0, 0.80, 0.55)
        soft.rotation_euler = (math.radians(42), math.radians(38), 0)


# ---- materials ----

def srgb(colour):
    # "#rrggbb", as the screen shows it, to the linear values a material takes.
    parts = [int(colour[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    return [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in parts] + [1.0]


class Nodes:
    def __init__(self, name):
        self.mat = bpy.data.materials.new(name)
        self.mat.use_nodes = True
        self.tree = self.mat.node_tree
        self.tree.nodes.clear()

    def add(self, kind, values=None, **settings):
        made = self.tree.nodes.new(kind)
        for key, value in settings.items():
            setattr(made, key, value)
        for key, value in (values or {}).items():
            if isinstance(value, bpy.types.NodeSocket):
                self.tree.links.new(value, made.inputs[key])
            else:
                made.inputs[key].default_value = value
        return made

    def maths(self, operation, a, b, c=0.0):
        return self.add("ShaderNodeMath", {0: a, 1: b, 2: c}, operation=operation).outputs[0]

    def noise(self, vector, scale, detail=4.0, roughness=0.55):
        return self.add("ShaderNodeTexNoise", {"Vector": vector, "Scale": scale, "Detail": detail, "Roughness": roughness}).outputs["Fac"]

    def stretch(self, vector, scale, turn=0.0):
        return self.add("ShaderNodeMapping", {"Vector": vector, "Scale": scale, "Rotation": (0, 0, turn)}).outputs["Vector"]

    def span(self, value, low, high, to_low=0.0, to_high=1.0):
        return self.add("ShaderNodeMapRange", {"Value": value, "From Min": low, "From Max": high, "To Min": to_low, "To Max": to_high}).outputs["Result"]

    def ramp(self, value, stops):
        node = self.add("ShaderNodeValToRGB", {"Fac": value})
        points = node.color_ramp.elements
        while len(points) < len(stops):
            points.new(0.5)
        for point, (at, colour) in zip(points, stops):
            point.position = at
            point.color = colour
        return node.outputs["Color"]

    def blend(self, factor, a, b, how="MIX"):
        # Sockets 6 and 7 are the colours, output 2 is theirs.
        return self.add("ShaderNodeMix", {0: factor, 6: a, 7: b}, data_type="RGBA", blend_type=how).outputs[2]

    def bump(self, height, strength, distance, normal=None):
        values = {"Height": height, "Strength": strength, "Distance": distance}
        if normal:
            values["Normal"] = normal
        return self.add("ShaderNodeBump", values).outputs["Normal"]

    def finish(self, **values):
        named = {k.replace("_", " "): v for k, v in values.items()}
        shader = self.add("ShaderNodeBsdfPrincipled", named)
        self.add("ShaderNodeOutputMaterial", {"Surface": shader.outputs["BSDF"]})
        return self.mat


def walnut(colours, upright=False, tint=1.0):
    # Grain along X (or Y when upright), in units of 100 page pixels.
    n = Nodes("Walnut")
    place = n.add("ShaderNodeNewGeometry").outputs["Position"]
    along = n.stretch(place, (1, 1, 1), math.radians(90) if upright else 0.0)
    # The growth lines wander, then swell into long flames.
    xyz = n.add("ShaderNodeSeparateXYZ", {"Vector": along})
    x, y = xyz.outputs["X"], xyz.outputs["Y"]
    wander = n.noise(n.stretch(along, (0.16, 0.55, 1)), 1.0, 3.0)
    slow = n.noise(n.stretch(along, (0.5, 2.4, 1)), 1.0, 3.0)
    bent = n.maths("ADD", y, n.maths("ADD", n.maths("MULTIPLY", wander, 1.5), n.maths("MULTIPLY", slow, 0.13)))
    line = n.add("ShaderNodeCombineXYZ", {"X": n.maths("MULTIPLY", x, 0.05), "Y": bent}).outputs["Vector"]
    bands = n.noise(n.stretch(line, (1, 5.5, 1)), 1.0, 5.0, 0.62)
    lines = n.noise(n.stretch(line, (6, 34, 1)), 1.0, 4.0, 0.6)
    fibres = n.noise(n.stretch(along, (2.2, 75, 1)), 1.0, 4.0, 0.7)
    tone = n.maths("ADD", n.maths("MULTIPLY", bands, 0.62), n.maths("ADD", n.maths("MULTIPLY", lines, 0.24), n.maths("MULTIPLY", fibres, 0.14)))
    deep, dark, mid, light = (srgb(c) for c in colours)
    wood = n.ramp(tone, [(0.33, deep), (0.44, dark), (0.54, mid), (0.68, light)])
    # Pores: short dark nicks along the grain.
    nicks = n.span(n.noise(n.stretch(along, (3.2, 62, 1)), 1.3, 2.0, 0.4), 0.60, 0.70)
    wood = n.blend(n.maths("MULTIPLY", nicks, 0.5), wood, [c * 0.35 for c in deep[:3]] + [1])
    patches = n.noise(place, 0.5, 2.0)
    wood = n.blend(1.0, wood, n.ramp(patches, [(0.3, (0.78, 0.76, 0.74, 1)), (0.7, (1.12, 1.1, 1.06, 1))]), "MULTIPLY")
    normal = n.bump(n.maths("SUBTRACT", fibres, nicks), 0.35, 0.02)
    return n.finish(Base_Color=wood, Roughness=n.span(lines, 0.3, 0.7, 0.42, 0.6), Normal=normal, Specular_IOR_Level=0.22)


def painted_plate(colour, worn):
    # Old black-brown paint on metal: mottled, scratched, and rubbed at the edges.
    n = Nodes("Plate")
    geometry = n.add("ShaderNodeNewGeometry")
    place = geometry.outputs["Position"]
    base = srgb(colour)
    mottle = n.noise(place, 1.4, 6.0, 0.65)
    paint = n.blend(1.0, base, n.ramp(mottle, [(0.3, (0.72, 0.72, 0.72, 1)), (0.72, (1.32, 1.28, 1.2, 1))]), "MULTIPLY")
    rounded = n.add("ShaderNodeBevel", {"Radius": 0.035}, samples=6).outputs["Normal"]
    lean = n.add("ShaderNodeVectorMath", {0: rounded, 1: geometry.outputs["Normal"]}, operation="DOT_PRODUCT").outputs["Value"]
    edge = n.maths("MULTIPLY", n.span(lean, 0.995, 0.85), n.span(n.noise(place, 7.0, 4.0), 0.40, 0.58))
    scratch = n.span(n.noise(n.stretch(place, (0.7, 26, 1), math.radians(24)), 1.0, 2.0, 0.3), 0.755, 0.78)
    paint = n.blend(n.maths("MULTIPLY", scratch, 0.12), paint, srgb(worn))
    paint = n.blend(n.maths("MULTIPLY", edge, 0.8), paint, srgb(worn))
    normal = n.bump(n.noise(place, 22.0, 5.0, 0.7), 0.16, 0.02)
    return n.finish(Base_Color=paint, Metallic=0.0, Roughness=n.span(mottle, 0.3, 0.7, 0.5, 0.68), Normal=normal, Specular_IOR_Level=0.25)


def metal(colour, roughness=0.3, spun=False, aged=0.0):
    n = Nodes("Metal")
    place = n.add("ShaderNodeTexCoord").outputs["Object"]
    stain = n.noise(place, 5.0, 5.0, 0.65)
    tone = n.blend(aged, srgb(colour), n.blend(1.0, srgb(colour), n.ramp(stain, [(0.32, (0.42, 0.34, 0.27, 1)), (0.7, (1.1, 1.08, 1.0, 1))]), "MULTIPLY"))
    values = dict(Base_Color=tone, Metallic=1.0, Roughness=n.span(stain, 0.3, 0.7, roughness * 0.8, roughness * 1.25))
    if spun:
        # Turned on a lathe: fine rings, and the fan of light they make.
        xyz = n.add("ShaderNodeSeparateXYZ", {"Vector": place})
        reach = n.maths("SQRT", n.maths("ADD", n.maths("MULTIPLY", xyz.outputs["X"], xyz.outputs["X"]), n.maths("MULTIPLY", xyz.outputs["Y"], xyz.outputs["Y"])), 0.0)
        ring = n.add("ShaderNodeCombineXYZ", {"X": reach}).outputs["Vector"]
        values["Normal"] = n.bump(n.noise(ring, 70.0, 2.0, 0.6), 0.12, 0.01)
        values["Anisotropic"] = 0.92
        values["Tangent"] = n.add("ShaderNodeTangent", direction_type="RADIAL", axis="Z").outputs["Tangent"]
    return n.finish(**values)


def plain(colour, roughness=0.4, glow=0.0, coat=0.0):
    n = Nodes("Plain")
    values = dict(Base_Color=srgb(colour), Roughness=roughness, Coat_Weight=coat, Coat_Roughness=0.15)
    if glow:
        values.update(Emission_Color=srgb(colour), Emission_Strength=glow)
    return n.finish(**values)


def glass():
    # Clear, with a reflection: no refraction, so it stays see-through in the picture.
    n = Nodes("Glass")
    edge = n.add("ShaderNodeLayerWeight", {"Blend": 0.32}).outputs["Facing"]
    clear = n.add("ShaderNodeBsdfTransparent", {"Color": (0.95, 0.88, 0.8, 1)}).outputs["BSDF"]
    shine = n.add("ShaderNodeBsdfGlossy", {"Color": (0.9, 0.82, 0.72, 1), "Roughness": 0.12}).outputs["BSDF"]
    mixed = n.add("ShaderNodeMixShader", {0: n.maths("ADD", n.maths("MULTIPLY", edge, 0.45), 0.07), 1: clear, 2: shine})
    n.add("ShaderNodeOutputMaterial", {"Surface": mixed.outputs["Shader"]})
    return n.mat


# ---- shapes ----

def smooth(obj, mat=None, bevel=0.0, segments=4):
    if bevel:
        made = obj.modifiers.new("Bevel", "BEVEL")
        made.width = bevel
        made.segments = segments
        made.limit_method = "ANGLE"
        made.angle_limit = math.radians(40)
    bpy.context.view_layer.objects.active = obj
    for face in obj.data.polygons:
        face.use_smooth = True
    sharp = obj.modifiers.new("Normals", "WEIGHTED_NORMAL")
    sharp.keep_sharp = True
    if mat:
        obj.data.materials.append(mat)
    return obj


def disc(radius, bottom, top, mat, bevel=0.0, top_radius=None, sides=128, axis="Z", at=(0, 0)):
    # A cylinder or cone from `bottom` to `top` along its axis.
    bpy.ops.mesh.primitive_cone_add(vertices=sides, radius1=radius, radius2=radius if top_radius is None else top_radius,
                                    depth=top - bottom, location=(0, 0, 0))
    obj = bpy.context.active_object
    middle = (bottom + top) / 2
    turn = Matrix.Rotation(math.radians(-90), 4, "X") if axis == "Y" else Matrix()
    move = Matrix.Translation((at[0], middle, at[1]) if axis == "Y" else (at[0], at[1], middle))
    obj.data.transform(move @ turn)
    return smooth(obj, mat, bevel)


def slab(x, y, width, height, bottom, top, mat=None, corner=0.0, bevel=0.0):
    # A block with rounded corners, centred on x, y.
    corner = max(corner, 0.0001)
    points = []
    for cx, cy, start in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
        for k in range(13 if corner > 0.001 else 1):
            a = math.radians(start + (k * 7.5 if corner > 0.001 else 45))
            points.append((x + cx * (width / 2 - corner) + corner * math.cos(a), y + cy * (height / 2 - corner) + corner * math.sin(a)))
    count = len(points)
    mesh = bpy.data.meshes.new("Slab")
    mesh.from_pydata([(px, py, z) for z in (bottom, top) for px, py in points], [],
                     [tuple(reversed(range(count))), tuple(range(count, 2 * count))]
                     + [(i, (i + 1) % count, count + (i + 1) % count, count + i) for i in range(count)])
    mesh.update()
    obj = bpy.data.objects.new("Slab", mesh)
    bpy.context.collection.objects.link(obj)
    return smooth(obj, mat, bevel)


def cut(obj, *shape, corner=0.0):
    # Takes a slab-shaped block out, before the bevel, so the cut's edges are rounded too.
    cutter = slab(*shape, corner=corner)
    cutter.hide_render = True
    hole = obj.modifiers.new("Cut", "BOOLEAN")
    hole.operation = "DIFFERENCE"
    hole.object = cutter
    obj.modifiers.move(len(obj.modifiers) - 1, 0)


def screw(x, y, radius, floor, angle, brass):
    head = disc(radius, floor, floor + radius * 0.55, brass, radius * 0.35, sides=48)
    slot = slab(0, 0, radius * 1.75, radius * 0.26, floor + radius * 0.42, floor + radius * 0.60, plain("#0d0906", 0.9))
    for part in (head, slot):
        part.matrix_world = Matrix.Translation((x, y, 0)) @ Matrix.Rotation(math.radians(angle), 4, "Z")


# ---- controls ----

def knob(theme, at):
    black, brass = plain(theme["bakelite"], 0.42, coat=0.35), metal(theme["brass"], 0.30, spun=True)
    parts = [disc(1.0, 0.0, 0.16, black, 0.05, top_radius=0.97)]
    # The grip: a fluted ring.
    grip = disc(0.86, 0.16, 0.46, None, 0.0, top_radius=0.80, sides=360)
    for v in grip.data.vertices:
        a, r = math.atan2(v.co.y, v.co.x), math.hypot(v.co.x, v.co.y)
        if r > 0.1:
            by = 1 - 0.028 * max(0.0, math.cos(a * 30)) ** 2
            v.co.x *= by
            v.co.y *= by
    grip.data.materials.append(black)
    parts.append(grip)
    parts.append(disc(0.63, 0.44, 0.50, plain("#080706", 0.6)))
    parts.append(disc(0.585, 0.46, 0.60, brass, 0.035))
    parts.append(slab(0, 0.765, 0.075, 0.25, 0.40, 0.485, plain(theme["cream"], 0.5, glow=0.25), 0.03, 0.01))
    return parts


def knob_small(theme, at):
    black = plain("#1b1916", 0.45, coat=0.25)
    return [disc(1.0, 0.0, 0.10, metal(theme["brass_frame"], 0.35, aged=0.5), 0.03),
            disc(0.86, 0.10, 0.45, black, 0.10, top_radius=0.80),
            slab(0, 0.48, 0.085, 0.52, 0.40, 0.475, plain(theme["cream"], 0.5, glow=0.3), 0.03, 0.01)]


def fader_cap(theme, at):
    bronze, dark = metal(theme["bronze"], 0.34, aged=0.35), metal("#2e2520", 0.42)
    parts = [slab(0, 0, 1.96, 1.46, 0, 0.30, dark, 0.10, 0.06)]
    # Ribs across it, highest at both ends, and the brass line.
    for y, tall, height in ((0.50, 0.34, 0.50), (0.20, 0.20, 0.40), (-0.24, 0.22, 0.38), (-0.53, 0.30, 0.48)):
        parts.append(slab(0, y, 1.90, tall, 0.2, height, bronze, 0.06, 0.07))
    parts.append(slab(0, -0.02, 1.90, 0.15, 0.2, 0.43, plain("#f0bd62", 0.35, glow=0.35), 0.03, 0.03))
    return parts


def slider_cap(theme, at):
    brass, worn = metal(theme["brass"], 0.30, aged=0.4), metal(theme["brass_frame"], 0.38, aged=0.6)
    parts = [slab(0, 0, 1.96, 1.50, 0, 0.30, worn, 0.22, 0.10)]
    for x in (-0.42, 0.0, 0.42):
        parts.append(slab(x, 0, 0.30, 1.42, 0.2, 0.46, brass, 0.10, 0.08))
    return parts


def valve(theme, at):
    # Lying on its back, so it stands up in the picture. Filaments from barely on to white hot.
    brass = metal(theme["brass"], 0.28, aged=0.45)
    hot = at ** 1.6
    parts = [slab(0, -0.08, 1.30, 1.50, -0.10, -0.02, plain("#1a0f08", 0.8, glow=0.02), 0.1),
             disc(0.80, -1.0, -0.80, brass, 0.05, axis="Y"),
             disc(0.80, 0.50, 0.60, brass, 0.03, axis="Y"),
             disc(0.80, 0.60, 0.80, brass, 0.03, top_radius=0.50, axis="Y"),
             disc(0.42, 0.80, 0.96, brass, 0.04, axis="Y"),
             disc(0.30, -0.80, -0.62, metal("#8a7a66", 0.4, aged=0.5), 0.03, top_radius=0.16, axis="Y")]
    for x in (-0.11, 0.11):
        parts.append(disc(0.062, -0.56, 0.22, plain("#ff8a2a", 0.5, glow=0.16 + 2.8 * hot), 0.02, axis="Y", at=(x, 0.10)))
        parts.append(disc(0.030, -0.50, 0.16, plain("#ffe0a0", 0.5, glow=0.22 + 2.4 * hot), 0.01, axis="Y", at=(x, 0.16)))
        parts.append(disc(0.014, -0.66, 0.32, metal("#9a8a74", 0.4), axis="Y", at=(x, 0.06)))
    parts.append(disc(0.74, -0.80, 0.50, glass(), axis="Y"))
    bpy.ops.object.light_add(type="POINT", location=(0, -0.15, 0.30))
    lamp = bpy.context.active_object
    lamp.data.energy = 2 + 16 * hot
    lamp.data.color = (1.0, 0.45, 0.13)
    lamp.data.shadow_soft_size = 0.15
    return parts


def led(theme, at):
    parts = [disc(1.0, 0.0, 0.34, metal(theme["brass"], 0.32, aged=0.4), 0.08)]
    bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=0.70, location=(0, 0, 0.26))
    dome = bpy.context.active_object
    dome.scale = (1, 1, 0.5)
    parts.append(smooth(dome, plain(theme["amber"], 0.25, glow=0.95) if at > 0.5 else plain("#2a1a0c", 0.15, coat=0.6)))
    return parts


def prism(points, bottom, top, mat):
    # A flat shape, its corners anticlockwise, stood up from bottom to top.
    count = len(points)
    mesh = bpy.data.meshes.new("Prism")
    mesh.from_pydata([(x, y, z) for z in (bottom, top) for x, y in points], [],
                     [tuple(reversed(range(count))), tuple(range(count, 2 * count))]
                     + [(i, (i + 1) % count, count + (i + 1) % count, count + i) for i in range(count)])
    mesh.update()
    obj = bpy.data.objects.new("Prism", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    return obj


def band(outer, inner, bottom, top, mat):
    # A flat ring (outer and inner outlines, the same count of corners, anticlockwise), stood up from bottom to top.
    count = len(outer)
    verts = [(x, y, z) for z in (bottom, top) for x, y in outer] + [(x, y, z) for z in (bottom, top) for x, y in inner]
    o0, o1, i0, i1 = 0, count, 2 * count, 3 * count
    faces = []
    for i in range(count):
        j = (i + 1) % count
        faces += [(o1 + i, o1 + j, i1 + j, i1 + i), (o0 + j, o0 + i, i0 + i, i0 + j),
                  (o0 + i, o0 + j, o1 + j, o1 + i), (i0 + j, i0 + i, i1 + i, i1 + j)]
    mesh = bpy.data.meshes.new("Band")
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    obj = bpy.data.objects.new("Band", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    return obj


def stadium(cx, cy, length, height, turn, steps=16):
    # A rounded bar's outline (ends half circles), centred at cx, cy and turned by turn degrees, anticlockwise.
    r, half = height / 2, (length - height) / 2
    pts = [(half + r * math.cos(math.radians(a)), r * math.sin(math.radians(a))) for a in [-90 + 180 * k / steps for k in range(steps + 1)]]
    pts += [(-half + r * math.cos(math.radians(a)), r * math.sin(math.radians(a))) for a in [90 + 180 * k / steps for k in range(steps + 1)]]
    c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    return [(cx + x * c - y * s, cy + x * s + y * c) for x, y in pts]


# The symbols on the transport keys, a little under half a key high, centred.
def symbol(name, bottom, top, mat):
    tri = lambda pts: prism(pts, bottom, top, mat)
    bar = lambda x0, y0, x1, y1: tri([(x0, y0), (x1, y0), (x1, y1), (x0, y1)])
    if name == "rec":
        return [disc(0.17, bottom, top, mat, sides=64)]
    if name == "stop":
        return [bar(-0.15, -0.15, 0.15, 0.15)]
    if name == "play":
        return [tri([(-0.14, -0.18), (0.18, 0.0), (-0.14, 0.18)])]
    if name == "rev":
        return [tri([(0.14, 0.18), (-0.18, 0.0), (0.14, -0.18)])]
    if name == "rtz":   # back to the start: a bar, and a triangle pointing at it
        return [bar(-0.22, -0.16, -0.16, 0.16), tri([(0.20, 0.17), (-0.13, 0.0), (0.20, -0.17)])]
    if name == "power":   # on and off: a ring open at the top, and a bar through the gap
        ring = [(0.17 * math.cos(math.radians(a)), 0.17 * math.sin(math.radians(a))) for a in range(120, 421, 10)]
        ring += [(0.115 * math.cos(math.radians(a)), 0.115 * math.sin(math.radians(a))) for a in range(420, 119, -10)]
        return [tri(ring), bar(-0.028, -0.01, 0.028, 0.22)]
    if name == "link":   # sync: two links of a chain, through each other, tilted
        rings = []
        for cx in (-0.105, 0.105):
            outer = stadium(cx, 0.0, 0.36, 0.20, 25)
            inner = stadium(cx, 0.0, 0.36 - 0.09, 0.20 - 0.09, 25)
            rings.append(band(outer, inner, bottom, top, mat))
        return rings
    if name == "eject":
        return [tri([(-0.19, -0.03), (0.19, -0.03), (0.0, 0.18)]), bar(-0.19, -0.18, 0.19, -0.10)]
    return []


FONT = os.path.join(HERE, "..", "page", "fonts", "BarlowSemiCondensed-Medium.ttf")


def engraved(text, size, bottom, top, mat):
    # Lettering in the panel's font (Barlow Semi Condensed, close to what TEAC engraved), centred, set into a face.
    curve = bpy.data.curves.new("Text", "FONT")
    curve.body = text
    curve.font = bpy.data.fonts.load(FONT, check_existing=True)
    curve.align_x, curve.align_y = "CENTER", "CENTER"
    curve.size = size
    curve.extrude = (top - bottom) / 2
    obj = bpy.data.objects.new("Text", curve)
    obj.location = (0, 0, (bottom + top) / 2)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    return obj


def key(theme, at, comp):
    # A transport key, as on a tape deck: a satin metal collar with a dark recess, and in it a deep key with its
    # symbol (or "text", engraved) set into the face; with both, the symbol above and the word under it. Lit, the key is latched down, its symbol glows in its colour, and
    # so does the lamp in the collar above it. With four frames (a slice key): up, lit, muted (up, its lamp red and its
    # number dim) and lit while muted (down, lamp red, number lit).
    frame = round(at * (comp["frames"] - 1))
    lit = frame in (1, 3)
    muted = comp["frames"] == 4 and frame >= 2
    glow = theme[comp.get("colour", "amber")]
    collar = metal(theme["nickel"], 0.24)
    body = slab(0, 0, 2.04, 1.40, 0.0, 0.22, collar, 0.18, 0.05)
    cut(body, 0, -0.05, 1.74, 1.06, 0.06, 0.40, corner=0.10)
    parts = [body, slab(0, -0.05, 1.74, 1.06, 0.0, 0.07, plain("#050403", 0.9), 0.10)]
    # The lamp: a lens across the top of the collar.
    lamp_mat = plain(theme["red"], 0.2, glow=5.0) if muted else plain(glow, 0.2, glow=6.0) if lit else plain("#2a241c", 0.15, coat=0.8)
    parts.append(slab(0, 0.585, 0.70, 0.07, 0.20, 0.245, lamp_mat, 0.03, 0.01))
    # The key: proud of the collar up, nearly flush down.
    top = 0.46 if lit else 0.62
    cap = theme["key_rec"] if comp.get("symbol") == "rec" else theme["key"]
    parts.append(slab(0, -0.05, 1.62, 0.96, 0.04, top, plain(cap, 0.38, coat=0.55), 0.09, 0.07))
    face = plain(glow, 0.3, glow=7.0) if lit else plain("#6d6455", 0.5) if muted else plain(theme["cream"], 0.45, glow=0.06)
    both = "text" in comp and "symbol" in comp
    shapes = [engraved(comp["text"], comp.get("size", 0.52), top - 0.03, top + 0.012, face)] if "text" in comp else []
    shapes += symbol(comp.get("symbol", ""), top - 0.03, top + 0.012, face) if "symbol" in comp else []
    for part in shapes:
        if part.type == "FONT":
            part.location.y -= 0.05 + (0.27 if both else 0.0)
        else:
            part.matrix_world = Matrix.Translation((0, -0.05 + (0.11 if both else 0.0), 0)) @ part.matrix_world
        parts.append(part)
    if lit:
        bpy.ops.object.light_add(type="POINT", location=(0, -0.05, top + 0.25))
        lamp = bpy.context.active_object
        lamp.data.energy = 3.0
        lamp.data.color = srgb(glow)[:3]
        lamp.data.shadow_soft_size = 0.3
    return parts


# The deck set: knobs and a fader cap to go with the transport keys. Satin nickel and the keys' dark caps, with an
# index lit like the keys' lamps.
def fluted(radius, bottom, top, top_radius, flutes, depth, mat):
    # A cylinder with grooves round it, for a grip.
    grip = disc(radius, bottom, top, None, 0.0, top_radius=top_radius, sides=flutes * 12)
    for v in grip.data.vertices:
        a, r = math.atan2(v.co.y, v.co.x), math.hypot(v.co.x, v.co.y)
        if r > 0.1:
            by = 1 - depth * max(0.0, math.cos(a * flutes)) ** 2
            v.co.x *= by
            v.co.y *= by
    grip.data.materials.append(mat)
    return smooth(grip)


def knob_deck(theme, at):
    # As a transport key seen from above: a nickel collar, the dark cap in it, a lit line across the cap, and a small
    # spun nickel centre.
    nickel, cap = metal(theme["nickel"], 0.22, spun=True), plain(theme["key"], 0.36, coat=0.55)
    glow = plain(theme["amber"], 0.3, glow=6.0)
    parts = [disc(1.0, 0.0, 0.14, metal(theme["nickel"], 0.26), 0.05),                 # the collar, on the panel
             slab(0, 0.92, 0.07, 0.12, 0.12, 0.17, glow, 0.03, 0.01),                  # its index, lit
             fluted(0.86, 0.12, 0.60, 0.82, 40, 0.03, cap),                            # the dark cap, fluted
             disc(0.34, 0.58, 0.68, nickel, 0.03),                                     # the spun centre
             slab(0, 0.60, 0.075, 0.38, 0.585, 0.625, glow, 0.03, 0.01)]               # the line, lit, from it to the edge
    return parts


def knob_deck_small(theme, at):
    # The big one made small: a nickel collar, a dark fluted cap, a lit line from a nickel centre to the edge. Its
    # line is cyan, the modulation's colour, so an attenuverter reads as one.
    nickel, cap = metal(theme["nickel"], 0.24, spun=True), plain(theme["key"], 0.38, coat=0.5)
    return [disc(1.0, 0.0, 0.12, metal(theme["nickel"], 0.30), 0.04),
            fluted(0.86, 0.10, 0.52, 0.82, 24, 0.04, cap),
            disc(0.30, 0.50, 0.60, nickel, 0.03),
            slab(0, 0.58, 0.11, 0.42, 0.51, 0.555, plain(theme["cyan"], 0.3, glow=6.0), 0.04, 0.01)]


def fader_cap_deck(theme, at):
    # As the keys: a dark cap in a nickel cradle, a lit line across it.
    nickel, cap = metal(theme["nickel"], 0.26), plain(theme["key"], 0.36, coat=0.55)
    parts = [slab(0, 0, 1.96, 1.40, 0.0, 0.26, nickel, 0.16, 0.06)]
    for y in (0.46, -0.46):
        parts.append(slab(0, y, 1.80, 0.36, 0.20, 0.52, cap, 0.08, 0.07))
    parts.append(slab(0, 0, 1.80, 0.40, 0.20, 0.40, cap, 0.06, 0.05))
    parts.append(slab(0, 0, 1.60, 0.09, 0.38, 0.43, plain(theme["amber"], 0.3, glow=6.0), 0.03, 0.01))
    return parts


CONTROLS = {"knob": knob, "knob_small": knob_small, "fader_cap": fader_cap, "slider_cap": slider_cap, "valve": valve, "led": led, "key": key,
            "knob_deck": knob_deck, "knob_deck_small": knob_deck_small, "fader_cap_deck": fader_cap_deck}
TURNS = ("knob", "knob_small", "knob_deck", "knob_deck_small")
ROUND = ("knob", "knob_small", "led", "knob_deck", "knob_deck_small")


# ---- pictures ----

def read_rgba(path):
    img = bpy.data.images.load(path, check_existing=False)
    pixels = np.array(img.pixels[:], dtype=np.float32).reshape((img.size[1], img.size[0], 4))[::-1]
    bpy.data.images.remove(img)
    return pixels


def write_rgba(path, pixels):
    img = bpy.data.images.new("Out", width=pixels.shape[1], height=pixels.shape[0], alpha=True)
    img.filepath_raw = path
    img.file_format = "PNG"
    img.pixels.foreach_set(pixels[::-1].ravel())
    img.save()
    bpy.data.images.remove(img)


def up_to_date(name, settings, theme, picture, force):
    # Keeps a stamp of everything the picture was made from, this script included.
    made_from = json.dumps([settings, theme, open(os.path.abspath(__file__)).read()], sort_keys=True)
    digest = hashlib.sha256(made_from.encode()).hexdigest()[:16]
    stamp = os.path.join(HERE, ".cache", name + ".sha256")
    same = not force and os.path.exists(picture) and os.path.exists(stamp) and open(stamp).read().strip() == digest
    return same, lambda: open(stamp, "w").write(digest + "\n")


def render_strip(scene, comp, theme, out_dir, force):
    picture = os.path.join(out_dir, comp["id"] + "_strip.png")
    same, done = up_to_date(comp["id"], comp, theme, picture, force)
    if same:
        print("[kept]", picture)
        return
    scene.render.resolution_x = scene.render.resolution_y = comp["tile"]
    tiles = []
    for i in range(comp["frames"]):
        at = i / max(1, comp["frames"] - 1)
        new_scene(scene, TILE_UNITS)
        make = CONTROLS[comp["type"]]
        parts = make(theme["palette"], at, comp) if comp["type"] == "key" else make(theme["palette"], at)
        if comp["type"] in TURNS:
            # All of it turns round the middle of the tile, clockwise, -135 to +135 degrees.
            bpy.context.view_layer.update()
            turn = Matrix.Rotation(math.radians(135 - 270 * at), 4, "Z")
            for part in parts:
                part.matrix_world = turn @ part.matrix_world
        frame = os.path.join(HERE, ".cache", f"{comp['id']}_f{i:03d}.png")
        scene.render.filepath = frame
        bpy.ops.render.render(write_still=True)
        tiles.append(read_rgba(frame))
        bpy.ops.outliner.orphans_purge(do_recursive=True)
    write_rgba(picture, np.vstack(tiles))
    done()
    print("[built]", picture)


def render_faceplate(scene, plan_file, theme, force):
    plan, colours = json.load(open(plan_file)), theme["palette"]
    folder = os.path.dirname(os.path.abspath(plan_file))
    out_dir = os.path.join(folder, "ui", "assets")
    os.makedirs(out_dir, exist_ok=True)
    picture = os.path.join(out_dir, "faceplate.png")
    same, done = up_to_date("faceplate_" + os.path.basename(folder), plan, theme, picture, force)
    if same:
        print("[kept]", picture)
        return
    scale = int(theme["render"]["faceplate_scale"])
    scene.render.resolution_x, scene.render.resolution_y = plan["width"] * scale, plan["height"] * scale
    # One unit is 100 pixels of the page. Boxes in the plan are left, top, width, height.
    w, h, cheek = plan["width"] / 100, plan["height"] / 100, plan["cheek"] / 100
    new_scene(scene, max(w, h), sun=2.75, sky=0.55, fill=False)

    def box(left, top, width, height, grow=0.0):
        return (left + width / 2) / 100 - w / 2, h / 2 - (top + height / 2) / 100, width / 100 + grow, height / 100 + grow

    screw_brass, frame_brass = metal(colours["brass"], 0.34, aged=0.6), metal(colours["brass_frame"], 0.36, aged=0.55)

    body = slab(0, 0, w - 2 * cheek + 0.04, h, 0, 0.50, walnut(colours["walnut"]), 0.0, 0.02)
    for side in (-1, 1):
        slab(side * (w / 2 - cheek / 2), 0, cheek - 0.02, h, 0, 0.66, walnut(colours["walnut_cheek"], upright=True), 0.03, 0.035)
    slab(0, 0, w, h, -0.1, 0.02, plain("#0a0705", 0.9))

    # The display, if it has one: a hole, with a raised brass frame round it.
    if plan.get("display"):
        x, y, dw, dh = box(*plan["display"])
        cut(body, x, y, dw - 0.04, dh - 0.04, 0.14, 1.0, corner=0.06)
        frame = slab(x, y, dw + 0.06, dh + 0.06, 0.40, 0.60, frame_brass, 0.11, 0.035)
        cut(frame, x, y, dw - 0.12, dh - 0.12, 0.0, 1.0, corner=0.06)
        slab(x, y, dw, dh, 0.10, 0.18, plain("#080806", 0.5))

    # Painted plates, let into the wood, each with its screws.
    paint = painted_plate(colours["plate"], colours["plate_edge"])
    for k, plate in enumerate(plan.get("plates", [])):
        x, y, pw, ph = box(*plate)
        cut(body, x, y, pw + 0.05, ph + 0.05, 0.30, 1.0, corner=0.08)
        slab(x, y, pw, ph, 0.20, 0.44, paint, 0.07, 0.022)
        for i, (sx, sy) in enumerate(((-1, 1), (1, 1), (-1, -1), (1, -1))):
            screw(x + sx * (pw / 2 - 0.085), y + sy * (ph / 2 - 0.085), 0.045, 0.43, 35 + 47 * i + 20 * k, screw_brass)

    # A well in the wood itself.
    for well in plan.get("wells", []):
        x, y, pw, ph = box(*well)
        cut(body, x, y, pw, ph, 0.36, 1.0, corner=0.08)
        slab(x, y, pw + 0.02, ph + 0.02, 0.28, 0.38, walnut(colours["walnut_well"]), 0.08)

    for i, (sx, sy) in enumerate(((-1, 1), (1, 1), (-1, -1), (1, -1))):
        screw(sx * (w / 2 - cheek - 0.15), sy * (h / 2 - 0.13), 0.075, 0.50, 40 + 63 * i, screw_brass)

    raw = os.path.join(HERE, ".cache", "faceplate.png")
    scene.render.filepath = raw
    bpy.ops.render.render(write_still=True)
    write_rgba(picture, read_rgba(raw))
    done()
    print("[built]", picture)


def render_wood(scene, theme, force):
    # Flat pieces of the faceplate's own walnut, in its light, and the four screws from its corners.
    colours, scale = theme["palette"], int(theme["render"]["faceplate_scale"])
    for piece in WOOD:
        picture = os.path.join(SKETCH, piece["id"] + ".jpg")
        same, done = up_to_date(piece["id"], piece, theme, picture, force)
        if same:
            print("[kept]", picture)
            continue
        w, h, (x, y) = piece["width"] / 100, piece["height"] / 100, piece["at"]
        new_scene(scene, max(w, h), sun=2.75, sky=0.55, fill=False)
        scene.camera.location = (x, y, 20)
        # Past the picture's edges, so none of them shows.
        slab(x, y, w + 1, h + 1, 0, 0.50, walnut(colours[piece["colours"]], upright=piece["upright"]))
        scene.render.resolution_x, scene.render.resolution_y = piece["width"] * scale, piece["height"] * scale
        image = scene.render.image_settings
        image.file_format, image.color_mode, image.quality = "JPEG", "RGB", 88
        scene.render.filepath = picture
        bpy.ops.render.render(write_still=True)
        image.file_format, image.color_mode = "PNG", "RGBA"
        done()
        print("[built]", picture)

    picture = os.path.join(SKETCH, "panel_screws.png")
    plan = {"tile": 64, "radius": 0.075}
    same, done = up_to_date("panel_screws", plan, theme, picture, force)
    if same:
        print("[kept]", picture)
        return
    # Two by two, each in the corner of the sheet it has on the panel: sketch.css slices it there.
    new_scene(scene, 0.32, sun=2.75, sky=0.55, fill=False)
    brass = metal(colours["brass"], 0.34, aged=0.6)
    for i, (sx, sy) in enumerate(((-1, 1), (1, 1), (-1, -1), (1, -1))):
        screw(sx * 0.08, sy * 0.08, plan["radius"], 0.0, 40 + 63 * i, brass)
    scene.render.resolution_x = scene.render.resolution_y = 2 * plan["tile"]
    raw = os.path.join(HERE, ".cache", "panel_screws.png")
    scene.render.filepath = raw
    bpy.ops.render.render(write_still=True)
    write_rgba(picture, read_rgba(raw))
    done()
    print("[built]", picture)


def solid_part(path, tile):
    # Where the object is in its first frame: left, top, width, height, each 0 to 1 of the tile.
    solid = read_rgba(path)[:tile, :, 3] > 0.98
    across, down = np.where(solid.any(axis=0))[0], np.where(solid.any(axis=1))[0]
    left, right, top, bottom = across[0] / tile, (across[-1] + 1) / tile, down[0] / tile, (down[-1] + 1) / tile
    return [round(float(v), 4) for v in (left, top, right - left, bottom - top)]


def write_crops(parts):
    # What lab.js needs to know about each picture.
    page = {p.get("as", p["type"]): {"file": p["id"] + "_strip.png", "frames": p["frames"],
                        "part": solid_part(os.path.join(PARTS, p["id"] + "_strip.png"), p["tile"]), "round": p["type"] in ROUND}
            for p in parts if os.path.exists(os.path.join(PARTS, p["id"] + "_strip.png"))}   # not yet rendered: left out
    with open(os.path.join(PARTS, "strips.js"), "w") as f:
        f.write("// Generated by build_library.py. Do not edit.\nwindow.RUMINATION_STRIPS = " + json.dumps(page) + ";\n")


def main():
    args = parse_args()
    theme = json.load(open(os.path.join(HERE, "theme.json")))
    parts = json.load(open(os.path.join(HERE, "parts.json")))
    if args.samples:
        theme["render"]["samples"] = args.samples
    os.makedirs(os.path.join(HERE, ".cache"), exist_ok=True)
    scene = bpy.context.scene
    configure(scene, theme["render"])
    if args.parts or args.only:
        for part in parts:
            if args.only in ("", part["id"]):
                render_strip(scene, part, theme, PARTS, args.force)
        write_crops(parts)
    if args.wood:
        render_wood(scene, theme, args.force)
    if args.panel:
        render_faceplate(scene, args.panel, theme, args.force)


if __name__ == "__main__":
    main()
