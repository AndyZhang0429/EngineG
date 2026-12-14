import math
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODEL_DIR = os.path.join(ROOT, "assets", "models", "table_scene")
TEXTURE_DIR = os.path.join(MODEL_DIR, "textures")

SIZE = 256


def clamp(value, low=0.0, high=1.0):
    return max(low, min(high, value))


def write_bmp(path, pixels, alpha=False):
    height = len(pixels)
    width = len(pixels[0])
    channels = 4 if alpha else 3
    row_size = ((width * channels + 3) // 4) * 4
    pixel_size = row_size * height
    file_size = 54 + pixel_size
    bit_count = 32 if alpha else 24

    header = bytearray()
    header += b"BM"
    header += struct.pack("<IHHI", file_size, 0, 0, 54)
    header += struct.pack("<IiiHHIIiiII", 40, width, height, 1, bit_count, 0, pixel_size, 2835, 2835, 0, 0)

    body = bytearray()
    for y in range(height - 1, -1, -1):
        row = bytearray()
        for x in range(width):
            r, g, b, a = pixels[y][x]
            row += bytes((int(clamp(b) * 255), int(clamp(g) * 255), int(clamp(r) * 255)))
            if alpha:
                row += bytes((int(clamp(a) * 255),))
        while len(row) < row_size:
            row.append(0)
        body += row

    with open(path, "wb") as file:
        file.write(header)
        file.write(body)


def hash_noise(x, y, seed=0):
    n = (x * 374761393 + y * 668265263 + seed * 982451653) & 0xFFFFFFFF
    n = (n ^ (n >> 13)) * 1274126177 & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def smooth_noise(x, y, scale, seed=0):
    fx = x / scale
    fy = y / scale
    x0 = int(math.floor(fx))
    y0 = int(math.floor(fy))
    tx = fx - x0
    ty = fy - y0
    tx = tx * tx * (3.0 - 2.0 * tx)
    ty = ty * ty * (3.0 - 2.0 * ty)

    a = hash_noise(x0, y0, seed)
    b = hash_noise(x0 + 1, y0, seed)
    c = hash_noise(x0, y0 + 1, seed)
    d = hash_noise(x0 + 1, y0 + 1, seed)

    return (a * (1.0 - tx) + b * tx) * (1.0 - ty) + (c * (1.0 - tx) + d * tx) * ty


def normal_from_height(height, strength):
    pixels = []
    for y in range(SIZE):
        row = []
        for x in range(SIZE):
            dx = height[y][(x + 1) % SIZE] - height[y][(x - 1) % SIZE]
            dy = height[(y + 1) % SIZE][x] - height[(y - 1) % SIZE][x]
            nx = -dx * strength
            ny = -dy * strength
            nz = 1.0
            length = math.sqrt(nx * nx + ny * ny + nz * nz)
            nx /= length
            ny /= length
            nz /= length
            row.append((nx * 0.5 + 0.5, ny * 0.5 + 0.5, nz * 0.5 + 0.5, 1.0))
        pixels.append(row)
    return pixels


def make_wood():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            grain = 0.5 + 0.5 * math.sin(x * 0.07 + smooth_noise(x, y, 42, 3) * 5.0)
            pore = smooth_noise(x, y, 3, 7)
            value = 0.42 + 0.18 * grain + 0.08 * pore
            albedo_row.append((value * 1.10, value * 0.72, value * 0.42, 1.0))
            height_row.append(grain * 0.65 + pore * 0.35)
            orm_row.append((0.95, 0.55 + 0.12 * pore, 0.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 1.3), orm


def make_ceramic():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            speckle = hash_noise(x, y, 11)
            value = 0.86 + 0.035 * speckle
            albedo_row.append((value, value * 0.98, value * 0.94, 1.0))
            height_row.append(smooth_noise(x, y, 2, 19) * 0.5)
            orm_row.append((0.98, 0.16 + 0.08 * speckle, 0.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 1.2), orm


def make_coffee():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            swirl = smooth_noise(x, y, 24, 23)
            value = 0.10 + 0.05 * swirl
            albedo_row.append((value * 1.2, value * 0.65, value * 0.28, 1.0))
            height_row.append(swirl)
            orm_row.append((0.97, 0.12, 0.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 0.6), orm


def make_glass():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            streak = 0.5 + 0.5 * math.sin(x * 0.16 + smooth_noise(x, y, 30, 29) * 3.0)
            value = 0.55 + 0.20 * streak
            albedo_row.append((value * 0.62, value * 0.86, value * 0.92, 1.0))
            height_row.append(smooth_noise(x, y, 26, 31) * 0.4 + streak * 0.1)
            orm_row.append((0.99, 0.055, 0.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 1.0), orm


def make_metal():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            brushed = 0.5 + 0.5 * math.sin(y * 0.35 + smooth_noise(x, y, 3, 37) * 2.0)
            value = 0.66 + 0.16 * brushed
            albedo_row.append((value * 0.96, value * 0.98, value, 1.0))
            height_row.append(brushed * 0.8)
            orm_row.append((0.99, 0.20 + 0.08 * brushed, 1.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 0.6), orm


def make_mirror():
    albedo = []
    normal = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        normal_row = []
        orm_row = []
        for x in range(SIZE):
            albedo_row.append((0.98, 0.98, 0.98, 1.0))
            normal_row.append((0.5, 0.5, 1.0, 1.0))
            orm_row.append((1.0, 0.005, 1.0, 1.0))
        albedo.append(albedo_row)
        normal.append(normal_row)
        orm.append(orm_row)
    return albedo, normal, orm


def make_plastic():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            cell = smooth_noise(x, y, 14, 41)
            value = 0.52 + 0.10 * cell
            albedo_row.append((value * 0.62, value * 0.82, value * 0.95, 1.0))
            height_row.append(smooth_noise(x, y, 6, 43) * 0.5)
            orm_row.append((0.97, 0.36 + 0.10 * cell, 0.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 0.9), orm


def make_rubber():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            bump = smooth_noise(x, y, 4, 47)
            value = 0.13 + 0.08 * bump
            albedo_row.append((value, value * 1.02, value * 0.98, 1.0))
            height_row.append(bump)
            orm_row.append((0.82 + 0.12 * bump, 0.86, 0.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 2.4), orm


def make_silicone():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            dimple = smooth_noise(x, y, 30, 53)
            value = 0.68 + 0.10 * dimple
            albedo_row.append((value * 0.95, value * 0.72, value * 0.76, 1.0))
            height_row.append(dimple * 0.5)
            orm_row.append((0.99, 0.34 + 0.12 * dimple, 0.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 1.0), orm


def make_lubricant():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            ripple = 0.5 + 0.5 * math.sin(
                math.sqrt((x - 128) ** 2 + (y - 128) ** 2) * 0.18
                + smooth_noise(x, y, 18, 59) * 6.0
            )
            value = 0.72 + 0.18 * ripple
            albedo_row.append((value * 0.74, value * 0.92, value, 1.0))
            height_row.append(ripple)
            orm_row.append((0.99, 0.035, 0.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 2.0), orm


def make_leather():
    albedo = []
    height = []
    orm = []
    for y in range(SIZE):
        albedo_row = []
        height_row = []
        orm_row = []
        for x in range(SIZE):
            grain = smooth_noise(x, y, 7, 61)
            fine = smooth_noise(x, y, 2, 67)
            value = 0.22 + 0.12 * grain + 0.04 * fine
            albedo_row.append((value * 1.15, value * 0.68, value * 0.42, 1.0))
            height_row.append(grain * 0.7 + fine * 0.3)
            orm_row.append((0.93, 0.58 + 0.12 * grain, 0.0, 1.0))
        albedo.append(albedo_row)
        height.append(height_row)
        orm.append(orm_row)
    return albedo, normal_from_height(height, 1.2), orm


MATERIALS = [
    ("wood", make_wood(), 0.55, 0.36, 0.22, 1.0, 1.0),
    ("ceramic", make_ceramic(), 0.86, 0.84, 0.78, 1.0, 1.0),
    ("coffee", make_coffee(), 0.10, 0.05, 0.02, 1.0, 1.0),
    ("glass", make_glass(), 0.55, 0.78, 0.86, 0.0513, 1.0),
    ("metal", make_metal(), 0.03, 0.03, 0.03, 1.0, 1.0),
    ("mirror", make_mirror(), 0.98, 0.98, 0.98, 1.0, 1.0),
    ("plastic", make_plastic(), 0.40, 0.62, 0.80, 1.0, 1.0),
    ("rubber", make_rubber(), 0.09, 0.09, 0.09, 1.0, 1.0),
    ("silicone", make_silicone(), 0.72, 0.50, 0.54, 1.0, 1.0),
    ("lubricant", make_lubricant(), 0.90, 0.95, 1.00, 0.020, 1.0),
    ("leather", make_leather(), 0.28, 0.16, 0.09, 1.0, 1.0),
]

# Absorption is Kd; reflection is the dielectric F0 or conductor tint.
REFLECTION = {
    "wood": (0.035, 0.030, 0.025),
    "ceramic": (0.040, 0.040, 0.040),
    "coffee": (0.040, 0.030, 0.020),
    "glass": (0.040, 0.040, 0.045),
    "metal": (0.780, 0.700, 0.500),
    "mirror": (0.980, 0.980, 0.980),
    "plastic": (0.040, 0.045, 0.050),
    "rubber": (0.020, 0.020, 0.020),
    "silicone": (0.040, 0.040, 0.040),
    "lubricant": (0.040, 0.040, 0.040),
    "leather": (0.025, 0.020, 0.015),
}

ROUGHNESS = {
    "wood": 0.55,
    "ceramic": 0.12,
    "coffee": 0.12,
    "glass": 0.035,
    "metal": 0.18,
    "mirror": 0.005,
    "plastic": 0.38,
    "rubber": 0.86,
    "silicone": 0.38,
    "lubricant": 0.020,
    "leather": 0.58,
}

IOR = {
    "glass": 1.50,
    "lubricant": 1.45,
}


class ObjBuilder:
    def __init__(self):
        self.positions = []
        self.normals = []
        self.uvs = []
        self.faces = []

    def face(self, material, corners):
        indices = []
        for position, normal, uv in corners:
            self.positions.append(position)
            self.normals.append(normal)
            self.uvs.append(uv)
            indices.append(len(self.positions))
        if len(indices) == 4:
            self.faces.append((material, [indices[0], indices[1], indices[2]]))
            self.faces.append((material, [indices[0], indices[2], indices[3]]))
        else:
            self.faces.append((material, indices))

    def write(self, path, mtl_name, material_names):
        with open(path, "w", encoding="utf-8", newline="\n") as file:
            file.write("# Procedural tabletop scene\n")
            file.write(f"mtllib {mtl_name}\n")

            for p in self.positions:
                file.write(f"v {p[0]:.6f} {p[1]:.6f} {p[2]:.6f}\n")
            for uv in self.uvs:
                file.write(f"vt {uv[0]:.6f} {uv[1]:.6f}\n")
            for n in self.normals:
                file.write(f"vn {n[0]:.6f} {n[1]:.6f} {n[2]:.6f}\n")

            for material in material_names:
                written = False
                for face_material, face in self.faces:
                    if face_material != material:
                        continue
                    if not written:
                        file.write(f"usemtl {material}\n")
                        written = True
                    file.write("f " + " ".join(
                        f"{index}/{index}/{index}" for index in face
                    ) + "\n")


def add_box(builder, center, size, material, uv_scale=1.0):
    cx, cy, cz = center
    hx, hy, hz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
    corners = [
        (cx - hx, cy - hy, cz - hz),
        (cx + hx, cy - hy, cz - hz),
        (cx + hx, cy + hy, cz - hz),
        (cx - hx, cy + hy, cz - hz),
        (cx - hx, cy - hy, cz + hz),
        (cx + hx, cy - hy, cz + hz),
        (cx + hx, cy + hy, cz + hz),
        (cx - hx, cy + hy, cz + hz),
    ]
    faces = [
        ((0, 3, 2, 1), (0, 0, -1)),
        ((4, 5, 6, 7), (0, 0, 1)),
        ((0, 1, 5, 4), (0, -1, 0)),
        ((3, 7, 6, 2), (0, 1, 0)),
        ((0, 4, 7, 3), (-1, 0, 0)),
        ((1, 2, 6, 5), (1, 0, 0)),
    ]
    for indices, normal in faces:
        u = uv_scale
        v = uv_scale
        uvs = [(0, 0), (u, 0), (u, v), (0, v)]
        builder.face(material, [
            (corners[index], normal, uvs[i]) for i, index in enumerate(indices)
        ])


def add_cylinder(builder, center, radius, height, material, segments=32, cap_material=None):
    cx, cy, cz = center
    bottom = cy
    top = cy + height
    cap_material = cap_material or material

    for i in range(segments):
        a0 = 2.0 * math.pi * i / segments
        a1 = 2.0 * math.pi * (i + 1) / segments
        x0, z0 = math.cos(a0), math.sin(a0)
        x1, z1 = math.cos(a1), math.sin(a1)
        u0, u1 = i / segments, (i + 1) / segments

        builder.face(material, [
            ((cx + radius * x0, bottom, cz + radius * z0), (x0, 0, z0), (u0, 0)),
            ((cx + radius * x0, top, cz + radius * z0), (x0, 0, z0), (u0, 1)),
            ((cx + radius * x1, top, cz + radius * z1), (x1, 0, z1), (u1, 1)),
            ((cx + radius * x1, bottom, cz + radius * z1), (x1, 0, z1), (u1, 0)),
        ])

    for is_top in (False, True):
        y = top if is_top else bottom
        normal = (0, 1, 0) if is_top else (0, -1, 0)
        for i in range(segments):
            a0 = 2.0 * math.pi * i / segments
            a1 = 2.0 * math.pi * (i + 1) / segments
            p0 = (cx + radius * math.cos(a0), y, cz + radius * math.sin(a0))
            p1 = (cx + radius * math.cos(a1), y, cz + radius * math.sin(a1))
            uv0 = (0.5 + 0.5 * math.cos(a0), 0.5 + 0.5 * math.sin(a0))
            uv1 = (0.5 + 0.5 * math.cos(a1), 0.5 + 0.5 * math.sin(a1))
            if is_top:
                corners = [(p0, normal, uv0), (p1, normal, uv1), ((cx, y, cz), normal, (0.5, 0.5))]
            else:
                corners = [(p1, normal, uv1), (p0, normal, uv0), ((cx, y, cz), normal, (0.5, 0.5))]
            builder.face(cap_material, corners)


def add_hollow_cylinder(
    builder,
    center,
    outer_radius,
    height,
    wall_thickness,
    bottom_thickness,
    material,
    segments=32
):
    """Open-top tapered glass vessel with an outer wall, inner wall and base."""
    cx, cy, cz = center
    outer_bottom_radius = outer_radius * 0.9
    outer_top_radius = outer_radius
    inner_top_radius = max(0.001, outer_top_radius - wall_thickness)
    inner_bottom_radius = max(0.001, outer_bottom_radius - wall_thickness)
    bottom = cy
    inner_bottom = cy + bottom_thickness
    top = cy + height

    for i in range(segments):
        a0 = 2.0 * math.pi * i / segments
        a1 = 2.0 * math.pi * (i + 1) / segments
        x0, z0 = math.cos(a0), math.sin(a0)
        x1, z1 = math.cos(a1), math.sin(a1)
        u0, u1 = i / segments, (i + 1) / segments

        builder.face(material, [
            ((cx + outer_bottom_radius * x0, bottom, cz + outer_bottom_radius * z0), (x0, 0, z0), (u0, 0)),
            ((cx + outer_top_radius * x0, top, cz + outer_top_radius * z0), (x0, 0, z0), (u0, 1)),
            ((cx + outer_top_radius * x1, top, cz + outer_top_radius * z1), (x1, 0, z1), (u1, 1)),
            ((cx + outer_bottom_radius * x1, bottom, cz + outer_bottom_radius * z1), (x1, 0, z1), (u1, 0)),
        ])

        # Inner wall, facing the cavity.
        builder.face(material, [
            ((cx + inner_bottom_radius * x0, inner_bottom, cz + inner_bottom_radius * z0), (-x0, 0, -z0), (u0, 0)),
            ((cx + inner_bottom_radius * x1, inner_bottom, cz + inner_bottom_radius * z1), (-x1, 0, -z1), (u1, 0)),
            ((cx + inner_top_radius * x1, top, cz + inner_top_radius * z1), (-x1, 0, -z1), (u1, 1)),
            ((cx + inner_top_radius * x0, top, cz + inner_top_radius * z0), (-x0, 0, -z0), (u0, 1)),
        ])

    # Outer base, facing down.
    for i in range(segments):
        a0 = 2.0 * math.pi * i / segments
        a1 = 2.0 * math.pi * (i + 1) / segments
        p0 = (cx + outer_bottom_radius * math.cos(a0), bottom, cz + outer_bottom_radius * math.sin(a0))
        p1 = (cx + outer_bottom_radius * math.cos(a1), bottom, cz + outer_bottom_radius * math.sin(a1))
        uv0 = (0.5 + 0.5 * math.cos(a0), 0.5 + 0.5 * math.sin(a0))
        uv1 = (0.5 + 0.5 * math.cos(a1), 0.5 + 0.5 * math.sin(a1))
        builder.face(material, [
            (p1, (0, -1, 0), uv1),
            (p0, (0, -1, 0), uv0),
            ((cx, bottom, cz), (0, -1, 0), (0.5, 0.5)),
        ])

    # Inner base, facing up into the cup.
    for i in range(segments):
        a0 = 2.0 * math.pi * i / segments
        a1 = 2.0 * math.pi * (i + 1) / segments
        p0 = (cx + inner_bottom_radius * math.cos(a0), inner_bottom, cz + inner_bottom_radius * math.sin(a0))
        p1 = (cx + inner_bottom_radius * math.cos(a1), inner_bottom, cz + inner_bottom_radius * math.sin(a1))
        uv0 = (0.5 + 0.5 * math.cos(a0), 0.5 + 0.5 * math.sin(a0))
        uv1 = (0.5 + 0.5 * math.cos(a1), 0.5 + 0.5 * math.sin(a1))
        builder.face(material, [
            (p0, (0, 1, 0), uv0),
            (p1, (0, 1, 0), uv1),
            ((cx, inner_bottom, cz), (0, 1, 0), (0.5, 0.5)),
        ])

    # Top rim, connecting outer and inner walls.
    for i in range(segments):
        a0 = 2.0 * math.pi * i / segments
        a1 = 2.0 * math.pi * (i + 1) / segments
        x0, z0 = math.cos(a0), math.sin(a0)
        x1, z1 = math.cos(a1), math.sin(a1)
        u0, u1 = i / segments, (i + 1) / segments
        builder.face(material, [
            ((cx + outer_top_radius * x0, top, cz + outer_top_radius * z0), (0, 1, 0), (u0, 1)),
            ((cx + outer_top_radius * x1, top, cz + outer_top_radius * z1), (0, 1, 0), (u1, 1)),
            ((cx + inner_top_radius * x1, top, cz + inner_top_radius * z1), (0, 1, 0), (u1, 0)),
            ((cx + inner_top_radius * x0, top, cz + inner_top_radius * z0), (0, 1, 0), (u0, 0)),
        ])


def add_ellipsoid(builder, center, radii, material, segments=32, rings=20):
    cx, cy, cz = center
    for ring in range(rings):
        v0 = math.pi * ring / rings
        v1 = math.pi * (ring + 1) / rings
        for seg in range(segments):
            u0 = 2.0 * math.pi * seg / segments
            u1 = 2.0 * math.pi * (seg + 1) / segments

            def point(u, v):
                x = math.sin(v) * math.cos(u)
                y = math.cos(v)
                z = math.sin(v) * math.sin(u)
                position = (cx + radii[0] * x, cy + radii[1] * y, cz + radii[2] * z)
                normal = (x / radii[0], y / radii[1], z / radii[2])
                length = math.sqrt(sum(component * component for component in normal))
                normal = tuple(component / length for component in normal)
                uv = (u / (2.0 * math.pi), v / math.pi)
                return position, normal, uv

            p00 = point(u0, v0)
            p10 = point(u1, v0)
            p11 = point(u1, v1)
            p01 = point(u0, v1)
            builder.face(material, [p00, p10, p11])
            builder.face(material, [p00, p11, p01])


def add_rounded_slab(
    builder,
    center,
    half_x,
    half_z,
    height,
    radius,
    material,
    steps=8
):
    cx, cy, cz = center
    radius = min(radius, half_x, half_z)
    points = []
    corners = [
        (cx + half_x - radius, cz + half_z - radius, 0.0, math.pi * 0.5),
        (cx - half_x + radius, cz + half_z - radius, math.pi * 0.5, math.pi),
        (cx - half_x + radius, cz - half_z + radius, math.pi, math.pi * 1.5),
        (cx + half_x - radius, cz - half_z + radius, math.pi * 1.5, math.pi * 2.0),
    ]

    for corner_x, corner_z, start, end in corners:
        for index in range(steps + 1):
            angle = start + (end - start) * index / steps
            points.append((
                corner_x + radius * math.cos(angle),
                corner_z + radius * math.sin(angle)
            ))

    points = points[:-1]
    count = len(points)
    bottom = cy
    top = cy + height

    for index in range(count):
        x0, z0 = points[index]
        x1, z1 = points[(index + 1) % count]
        nx = (x0 + x1) * 0.5 - cx
        nz = (z0 + z1) * 0.5 - cz
        length = math.sqrt(nx * nx + nz * nz)
        normal = (nx / length, 0.0, nz / length)
        u0 = index / count
        u1 = (index + 1) / count
        builder.face(material, [
            ((x0, bottom, z0), normal, (u0, 0.0)),
            ((x1, bottom, z1), normal, (u1, 0.0)),
            ((x1, top, z1), normal, (u1, 1.0)),
            ((x0, top, z0), normal, (u0, 1.0)),
        ])

    for index in range(count):
        x0, z0 = points[index]
        x1, z1 = points[(index + 1) % count]
        uv0 = (0.5 + (x0 - cx) / (2.0 * half_x), 0.5 + (z0 - cz) / (2.0 * half_z))
        uv1 = (0.5 + (x1 - cx) / (2.0 * half_x), 0.5 + (z1 - cz) / (2.0 * half_z))
        builder.face(material, [
            ((cx, top, cz), (0, 1, 0), (0.5, 0.5)),
            ((x0, top, z0), (0, 1, 0), uv0),
            ((x1, top, z1), (0, 1, 0), uv1),
        ])
        builder.face(material, [
            ((cx, bottom, cz), (0, -1, 0), (0.5, 0.5)),
            ((x1, bottom, z1), (0, -1, 0), uv1),
            ((x0, bottom, z0), (0, -1, 0), uv0),
        ])


def add_handle(builder, center, major_radius, minor_radius, material, segments=24, sides=12):
    cx, cy, cz = center
    for i in range(segments):
        u0 = -math.pi * 0.5 + math.pi * i / segments
        u1 = -math.pi * 0.5 + math.pi * (i + 1) / segments
        for j in range(sides):
            v0 = 2.0 * math.pi * j / sides
            v1 = 2.0 * math.pi * (j + 1) / sides

            def point(u, v):
                x = (major_radius + minor_radius * math.cos(v)) * math.cos(u)
                y = (major_radius + minor_radius * math.cos(v)) * math.sin(u)
                z = minor_radius * math.sin(v)
                normal = (math.cos(v) * math.cos(u), math.cos(v) * math.sin(u), math.sin(v))
                return (cx + x, cy + y, cz + z), normal, (u / math.pi, v / (2.0 * math.pi))

            p00 = point(u0, v0)
            p10 = point(u1, v0)
            p11 = point(u1, v1)
            p01 = point(u0, v1)
            builder.face(material, [p00, p10, p11])
            builder.face(material, [p00, p11, p01])


def build():
    os.makedirs(TEXTURE_DIR, exist_ok=True)

    material_names = []
    for name, channels, r, g, b, alpha, metallic in MATERIALS:
        material_names.append(name)
        albedo, normal, orm = channels

        if alpha < 1.0:
            for y in range(SIZE):
                for x in range(SIZE):
                    ar, ag, ab, _ = albedo[y][x]
                    albedo[y][x] = (ar, ag, ab, alpha)

        write_bmp(os.path.join(TEXTURE_DIR, f"{name}_albedo.bmp"), albedo, alpha=alpha < 1.0)
        write_bmp(os.path.join(TEXTURE_DIR, f"{name}_normal.bmp"), normal)
        write_bmp(os.path.join(TEXTURE_DIR, f"{name}_orm.bmp"), orm)

    builder = ObjBuilder()

    # Tabletop and legs.
    add_box(builder, (0.0, -0.08, 0.0), (3.8, 0.16, 2.4), "wood", uv_scale=2.0)
    for x in (-1.6, 1.6):
        for z in (-1.0, 1.0):
            add_box(builder, (x, -0.70, z), (0.16, 1.24, 0.16), "wood", uv_scale=0.8)

    # Ceramic cup and handle.
    add_cylinder(builder, (-1.35, 0.0, -0.10), 0.21, 0.30, "ceramic", 32, "ceramic")
    add_cylinder(builder, (-1.35, 0.30, -0.10), 0.185, 0.012, "coffee", 32, "coffee")
    add_handle(builder, (-1.14, 0.17, -0.10), 0.105, 0.022, "ceramic", 20, 10)

    # Open-top glass cup with a real wall cavity and a glass handle.
    add_hollow_cylinder(builder, (-0.55, 0.0, 0.25), 0.16, 0.56, 0.014, 0.025, "glass", 32)

    # Thin metal mirror sheet behind the glass cup.
    add_box(builder, (-0.72, 0.30, -0.52), (0.72, 0.60, 0.020), "mirror", uv_scale=1.0)

    # Plastic and rubber mats.
    add_box(builder, (-0.15, 0.01, 0.65), (1.0, 0.02, 0.55), "plastic", uv_scale=1.5)
    add_box(builder, (0.85, 0.008, 0.85), (0.55, 0.016, 0.38), "rubber", uv_scale=1.2)

    # Smooth silicone slab, fully coated with a thin lubricant layer.
    add_rounded_slab(builder, (0.15, 0.0, -0.55), 0.24, 0.15, 0.10, 0.06, "silicone", 8)
    add_rounded_slab(builder, (0.15, 0.101, -0.55), 0.234, 0.144, 0.008, 0.054, "lubricant", 8)

    # Leather box with metal clasp and lid decoration.
    add_box(builder, (1.15, 0.19, 0.30), (0.75, 0.38, 0.55), "leather", uv_scale=1.2)
    add_box(builder, (1.15, 0.42, 0.30), (0.78, 0.08, 0.58), "leather", uv_scale=1.2)
    add_box(builder, (1.15, 0.25, 0.59), (0.16, 0.14, 0.04), "metal", uv_scale=1.0)
    add_box(builder, (1.15, 0.465, 0.03), (0.62, 0.015, 0.03), "metal", uv_scale=1.0)
    add_box(builder, (1.15, 0.465, 0.57), (0.62, 0.015, 0.03), "metal", uv_scale=1.0)

    obj_path = os.path.join(MODEL_DIR, "table_scene.obj")
    mtl_path = os.path.join(MODEL_DIR, "table_scene.mtl")
    pbr_path = os.path.join(MODEL_DIR, "table_scene.pbr")

    builder.write(obj_path, "table_scene.mtl", material_names)

    with open(mtl_path, "w", encoding="utf-8", newline="\n") as file:
        for name, channels, r, g, b, alpha, metallic in MATERIALS:
            file.write(f"newmtl {name}\n")
            file.write(f"Kd {r:.4f} {g:.4f} {b:.4f}\n")
            rr, rg, rb = REFLECTION[name]
            file.write(f"Ks {rr:.4f} {rg:.4f} {rb:.4f}\n")
            file.write(f"Ns {max(1.0, (1.0 - ROUGHNESS[name]) * 100.0):.1f}\n")
            file.write(f"d {alpha:.4f}\n")
            file.write(f"map_Kd textures/{name}_albedo.bmp\n")
            file.write(f"map_Bump textures/{name}_normal.bmp\n\n")

    with open(pbr_path, "w", encoding="utf-8", newline="\n") as file:
        for name, channels, r, g, b, alpha, metallic in MATERIALS:
            file.write(
                f"{name} albedo=textures/{name}_albedo.bmp "
                f"normal=textures/{name}_normal.bmp "
                f"orm=textures/{name}_orm.bmp "
                f"metallic=1.0 roughness=1.0 normalScale=1.0 alpha={alpha:.3f} "
                f"reflection={REFLECTION[name][0]:.3f},{REFLECTION[name][1]:.3f},{REFLECTION[name][2]:.3f} "
                f"ior={IOR.get(name, 0.0):.3f}\n"
            )

    print(f"wrote {obj_path}")
    print(f"wrote {mtl_path}")
    print(f"wrote {pbr_path}")


if __name__ == "__main__":
    build()
