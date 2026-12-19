"""Geometry, enamel and studio illumination for the winter music-box icon."""
import math
from math import pi, cos, sin, tau, sqrt

import bpy
from mathutils import Vector

scene = bpy.context.scene
assert bpy.app.background and len(scene.objects) == 0
scene.render.engine = "CYCLES"
scene.cycles.samples = 26
scene.cycles.adaptive_threshold = .022
scene.cycles.use_denoising = True
scene.render.film_transparent = True
scene.render.resolution_x = scene.render.resolution_y = 512
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.color_mode = "RGBA"
scene.render.filepath = OUTPUT
scene.view_settings.view_transform = "AgX"
scene.view_settings.look = "AgX - Medium High Contrast"
scene.world = bpy.data.worlds.new("Rose studio")
scene.world.color = (.43, .30, .23)


def material(name, colour, metallic, roughness, coat=0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    for prop, value in [("Base Color", (*colour, 1)), ("Metallic", metallic),
                        ("Roughness", roughness), ("Coat Weight", coat),
                        ("Coat Roughness", .13)]:
        bsdf.inputs[prop].default_value = value
    return mat


red = material("Cranberry enamel", (.46, .004, .011), .52, .29, .32)
gold = material("Gold leaf", (.99, .60, .14), .79, .27, .15)
brass = material("Antique brass", (.62, .29, .055), .87, .20)
pearl = material("Champagne", (1, .82, .37), .6, .17)

# Fine metallic dust in the red surface. The clear outer coat stays smooth.
nt = red.node_tree
noise = nt.nodes.new("ShaderNodeTexNoise")
noise.inputs["Scale"].default_value = 169
noise.inputs["Detail"].default_value = 1
ramp = nt.nodes.new("ShaderNodeValToRGB")
ramp.color_ramp.elements[0].position = .39
ramp.color_ramp.elements[0].color = (.32, .002, .01, 1)
ramp.color_ramp.elements[1].position = .76
ramp.color_ramp.elements[1].color = (.96, .084, .025, 1)
mid = ramp.color_ramp.elements.new(.67)
mid.color = (.51, .006, .011, 1)
nt.links.new(noise.outputs["Fac"], ramp.inputs["Fac"])
nt.links.new(ramp.outputs["Color"], nt.nodes.get("Principled BSDF").inputs["Base Color"])


def finish(name, mat, smooth=True):
    obj = bpy.context.object
    obj.name = name
    obj.data.materials.append(mat)
    if smooth:
        for poly in obj.data.polygons:
            poly.use_smooth = True
    return obj


def bead(at, radius, mat, scale=(1, 1, 1), large=False):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=128 if large else 16,
                                         ring_count=80 if large else 10,
                                         radius=radius, location=at)
    o = finish("Glass" if large else "Stud", mat)
    o.scale = scale
    return o


def ring(at, radius, wire, mat, tilt=(0, 0, 0)):
    bpy.ops.mesh.primitive_torus_add(major_radius=radius, minor_radius=wire,
                                     major_segments=80, minor_segments=12,
                                     location=at, rotation=tilt)
    finish("Bezel", mat)


bead((0, 0, 0), 1, red, large=True)
# Stamped, fluted brass cap with a curled hanger.
bpy.ops.mesh.primitive_cylinder_add(vertices=80, radius=.186, depth=.18, location=(0, 0, 1.032))
cap = finish("Cap", brass)
bevel = cap.modifiers.new("Rolled rim", "BEVEL")
bevel.width = .023
bevel.segments = 3
for i in range(28):
    a = i * tau / 28
    bead((.182*cos(a), .182*sin(a), 1.018), .024, gold, (1, 1, 3.65))
for h, radius, wire, mat in [(.973, .195, .011, brass), (1.086, .195, .014, gold),
                             (1.108, .17, .012, pearl), (1.12, .106, .013, brass)]:
    ring((0, 0, h), radius, wire, mat)
ring((0, 0, 1.217), .126, .022, gold, (pi/2, 0, -.25))

# Project filigree onto the sphere instead of placing a flat decal over it.
def shell(x, z, offset=.005):
    return x, -sqrt(1 - x*x - z*z) - offset, z


def stroke(verts, width, mat=gold):
    curve = bpy.data.curves.new("Gilt line", "CURVE")
    curve.dimensions = "3D"
    curve.bevel_depth = width
    curve.bevel_resolution = 3
    curve.use_fill_caps = True
    spl = curve.splines.new("POLY")
    samples = []
    for a, b in zip(verts, verts[1:]):
        for i in range(8):
            samples.append(shell(*(a + (b-a)*(i/8))))
    samples.append(shell(*verts[-1]))
    spl.points.add(len(samples)-1)
    for point, xyz in zip(spl.points, samples):
        point.co = (*xyz, 1)
    obj = bpy.data.objects.new("Raised snowflake", curve)
    scene.collection.objects.link(obj)
    curve.materials.append(mat)


for i in range(6):
    angle = i * tau / 6
    axis = Vector((sin(angle), cos(angle)))
    cross = Vector((cos(angle), -sin(angle)))
    stroke([axis*.06, axis*.592], .026)
    for sign in [-1, 1]:
        flank = sign*cross
        stroke([axis*.285, axis*.425 + flank*.15], .021)
        stroke([axis*.419, axis*.527 + flank*.104], .019)
        stroke([axis*.102, axis*.196 + flank*.113, axis*.295], .018)
        bead(shell(*(axis*.425 + flank*.15)), .026, pearl)
    bead(shell(*(axis*.605)), .037, gold)
    between = Vector((sin(angle+pi/6), cos(angle+pi/6)))
    stroke([between*.203, between*.317], .015, pearl)
    bead(shell(*(between*.341)), .029, pearl)
    for r, size in [(.412, .015), (.61, .022), (.68, .011)]:
        bead(shell(*(between*r)), size, gold)

ring((0, -1, 0), .102, .025, gold, (pi/2, 0, 0))
bead((0, -1.012, 0), .086, pearl, (1, .5, 1))
for i in range(36):
    a = i * tau / 36
    u, v = Vector((sin(a), cos(a))), Vector((cos(a), -sin(a)))
    if i % 3 == 0:
        p = u * .802
        stroke([p-.068*u, p+.068*u], .012, pearl)
        stroke([p-.054*v, p+.054*v], .012, pearl)
        bead(shell(*p), .028, pearl)
    else:
        bead(shell(*(u*.802)), .013 if i%2 else .018, gold)

# Wide fill, a narrow overhead strip and two warm rims for specular metal.
def panel(where, energy, dims, tint):
    bpy.ops.object.light_add(type="AREA", location=where)
    light = bpy.context.object
    light.rotation_euler = (-light.location).to_track_quat("-Z", "Y").to_euler()
    light.data.shape = "RECTANGLE"
    light.data.size, light.data.size_y = dims
    light.data.energy = energy
    light.data.color = tint


panel((-3.8, -2, 4.2), 440, (3, 1.35), (1, .89, .79))
panel((3.3, .5, 2.5), 520, (1.5, 3), (1, .70, .45))
panel((-2.1, 2, -.4), 380, (.8, 2), (1, .47, .19))
panel((.2, -4.5, -2.3), 80, (4.9, 2), (1, .74, .60))
bpy.ops.object.camera_add(location=(0, -8, .58))
camera = bpy.context.object
camera.rotation_euler = (Vector((0, 0, .18)) - camera.location).to_track_quat("-Z", "Y").to_euler()
camera.data.type = "ORTHO"
camera.data.ortho_scale = 2.49
scene.camera = camera
bpy.ops.render.render(write_still=True)
result = {"objects": len(scene.objects), "blender": bpy.app.version_string,
          "png": scene.render.filepath, "samples": scene.cycles.samples}
