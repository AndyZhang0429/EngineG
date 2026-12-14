#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""egm_pack.py -- package a model into a single .egm (EngineG Model) file.

The .egm container stores geometry, materials, textures and the node hierarchy in
one self-contained file. This tool is the reference *writer* for the format; the
engine reads the result through src/engine/objects/EgmModel.cpp.

Layout (all little endian, every chunk offset 16-byte aligned):

    EGM1
    +-- Header            64 bytes
    +-- Chunk table       40 bytes per entry
    +-- META              UTF-8 JSON manifest (zlib)
    +-- GEOM              SoA vertex attribute block (zlib)
    +-- INDX              index block (zlib)
    +-- TEXT x N          one PNG per unique texture (stored as-is)
    +-- THMB              optional PNG thumbnail (stored as-is)

Only the Python standard library is required. Pillow is used when available
because its PNG encoder is smaller; pass --encoder raw to force the built-in one.

Examples:
    python tools/egm_pack.py assets/models/table_scene/table_scene.obj
    python tools/egm_pack.py assets/models/table_scene/table_scene.obj -o out.egm --verify
    python tools/egm_pack.py --info assets/models/table_scene/table_scene.egm
"""

import argparse
import hashlib
import json
import os
import struct
import sys
import zlib

# ---------------------------------------------------------------- constants

MAGIC = b"EGM1"
MAJOR = 1
MINOR = 0
HEADER_SIZE = 64
CHUNK_ENTRY_SIZE = 40
CHUNK_ALIGN = 16

CODEC_RAW = 0
CODEC_ZSTD = 1
CODEC_ZLIB = 2
CODEC_NAMES = {CODEC_RAW: "raw", CODEC_ZSTD: "zstd", CODEC_ZLIB: "zlib"}


def fourcc(text):
    return struct.unpack("<I", text.encode("ascii"))[0]


CHUNK_STRT = fourcc("STRT")
CHUNK_META = fourcc("META")
CHUNK_GEOM = fourcc("GEOM")
CHUNK_INDX = fourcc("INDX")
CHUNK_MATL = fourcc("MATL")
CHUNK_TEXT = fourcc("TEXT")
CHUNK_NODE = fourcc("NODE")
CHUNK_THMB = fourcc("THMB")

CHUNK_NAMES = {
    CHUNK_STRT: "STRT",
    CHUNK_META: "META",
    CHUNK_GEOM: "GEOM",
    CHUNK_INDX: "INDX",
    CHUNK_MATL: "MATL",
    CHUNK_TEXT: "TEXT",
    CHUNK_NODE: "NODE",
    CHUNK_THMB: "THMB",
}

FLAG_COMPRESSED = 1 << 0
FLAG_THUMBNAIL = 1 << 1
FLAG_NODES = 1 << 2
FLAG_MATERIALS_BINARY = 1 << 3

# Sanity limits mirrored by the C++ loader.
MAX_VERTICES = 1 << 24
MAX_INDICES = 1 << 26
MAX_TEXTURE_DIMENSION = 16384
MAX_CHUNK_BYTES = 1 << 30


def align(value, boundary=CHUNK_ALIGN):
    return (value + boundary - 1) & ~(boundary - 1)


# ---------------------------------------------------------------- hashing


def sha256_hex(data):
    return hashlib.sha256(data).hexdigest()


# ---------------------------------------------------------------- PNG


def _png_chunk(tag, payload):
    return (
        struct.pack(">I", len(payload))
        + tag
        + payload
        + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF)
    )


def encode_png_raw(width, height, rgba, level=9):
    """Filter-0 PNG written with zlib only (no optional dependencies)."""
    stride = width * 4
    rows = [b"\x00" + rgba[y * stride:(y + 1) * stride] for y in range(height)]
    raw = b"".join(rows)
    return (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
        + _png_chunk(b"IDAT", zlib.compress(raw, level))
        + _png_chunk(b"IEND", b"")
    )


def encode_png(width, height, rgba, encoder="auto", level=9):
    if encoder in ("auto", "pillow"):
        try:
            import io

            from PIL import Image

            buffer = io.BytesIO()
            # frombytes keeps rows top-down, exactly like the BGRA/BGR source.
            image = Image.frombytes("RGBA", (width, height), bytes(rgba))
            image.save(buffer, format="PNG", optimize=True)
            return buffer.getvalue()
        except Exception:  # pragma: no cover - Pillow is optional
            if encoder == "pillow":
                raise
    return encode_png_raw(width, height, rgba, level)


_PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


def decode_png(data):
    """Decode 8-bit RGB/RGBA/gray PNG into top-down RGBA bytes."""
    if data[:8] != _PNG_SIGNATURE:
        raise ValueError("not a PNG file")

    pos = 8
    width = height = 0
    bit_depth = color_type = 0
    interlace = 0
    compression = b""

    while pos + 8 <= len(data):
        length = struct.unpack_from(">I", data, pos)[0]
        tag = data[pos + 4:pos + 8]
        payload = data[pos + 8:pos + 8 + length]
        pos += 12 + length

        if tag == b"IHDR":
            width, height, bit_depth, color_type, _, _, interlace = struct.unpack(
                ">IIBBBBB", payload
            )
        elif tag == b"IDAT":
            compression += payload
        elif tag == b"IEND":
            break

    if bit_depth != 8 or interlace != 0:
        raise ValueError("unsupported PNG (bit depth %d, interlace %d)" % (bit_depth, interlace))

    channels = {0: 1, 2: 3, 4: 2, 6: 4}.get(color_type)
    if channels is None:
        raise ValueError("unsupported PNG color type %d" % color_type)

    raw = zlib.decompress(compression)
    stride = width * channels
    out = bytearray(width * height * 4)
    previous = bytearray(stride)
    offset = 0

    for y in range(height):
        filter_type = raw[offset]
        offset += 1
        line = bytearray(raw[offset:offset + stride])
        offset += stride

        if filter_type == 1:
            for i in range(channels, stride):
                line[i] = (line[i] + line[i - channels]) & 0xFF
        elif filter_type == 2:
            for i in range(stride):
                line[i] = (line[i] + previous[i]) & 0xFF
        elif filter_type == 3:
            for i in range(stride):
                left = line[i - channels] if i >= channels else 0
                line[i] = (line[i] + ((left + previous[i]) >> 1)) & 0xFF
        elif filter_type == 4:
            for i in range(stride):
                left = line[i - channels] if i >= channels else 0
                up = previous[i]
                up_left = previous[i - channels] if i >= channels else 0
                line[i] = (line[i] + _paeth(left, up, up_left)) & 0xFF
        elif filter_type != 0:
            raise ValueError("invalid PNG filter %d" % filter_type)

        row_out = y * width * 4
        if channels == 4:
            out[row_out:row_out + width * 4] = line
        elif channels == 3:
            for x in range(width):
                out[row_out + x * 4:row_out + x * 4 + 3] = line[x * 3:x * 3 + 3]
                out[row_out + x * 4 + 3] = 255
        elif channels == 2:
            for x in range(width):
                value = line[x * 2]
                out[row_out + x * 4:row_out + x * 4 + 4] = bytes((value, value, value, line[x * 2 + 1]))
        else:
            for x in range(width):
                value = line[x]
                out[row_out + x * 4:row_out + x * 4 + 4] = bytes((value, value, value, 255))

        previous = line

    return width, height, bytes(out)


def _paeth(a, b, c):
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def decode_bmp(data):
    """Decode an uncompressed 24/32-bit BMP into top-down RGBA bytes."""
    if data[:2] != b"BM":
        raise ValueError("not a BMP file")

    pixel_offset = struct.unpack_from("<I", data, 10)[0]
    header_size = struct.unpack_from("<I", data, 14)[0]

    if header_size < 40:
        raise ValueError("unsupported BMP header size %d" % header_size)

    width = struct.unpack_from("<i", data, 18)[0]
    height = struct.unpack_from("<i", data, 22)[0]
    bit_count = struct.unpack_from("<H", data, 28)[0]
    compression = struct.unpack_from("<I", data, 30)[0]

    if bit_count not in (24, 32):
        raise ValueError("unsupported BMP bit count %d" % bit_count)
    if compression != 0:
        raise ValueError("compressed BMP is not supported")

    top_down = height < 0
    height = abs(height)
    stride = ((width * bit_count + 31) // 32) * 4
    channels = bit_count // 8
    out = bytearray(width * height * 4)

    for y in range(height):
        source_y = y if top_down else height - 1 - y
        row = pixel_offset + source_y * stride
        row_out = y * width * 4
        for x in range(width):
            base = row + x * channels
            target = row_out + x * 4
            out[target] = data[base + 2]        # R
            out[target + 1] = data[base + 1]    # G
            out[target + 2] = data[base]        # B
            # BMP alpha is not a material opacity mask in these source
            # textures; material alpha comes from the .pbr/.egm manifest.
            out[target + 3] = 255

    return width, height, bytes(out)


def decode_image(path):
    with open(path, "rb") as handle:
        data = handle.read()

    if data[:8] == _PNG_SIGNATURE:
        return decode_png(data)
    if data[:2] == b"BM":
        return decode_bmp(data)
    raise ValueError("unsupported image format: %s" % path)


# ---------------------------------------------------------------- geometry

DEC_F32 = 0
DEC_HALF = 1
DEC_I16 = 2
DEC_U8 = 3

FORMATS = {
    "POSITION": {"F32x3": (DEC_F32, 3, 4), "I16x3": (DEC_I16, 3, 2)},
    "NORMAL": {"F32x3": (DEC_F32, 3, 4), "OCT16": (DEC_I16, 2, 2)},
    "UV0": {"F32x2": (DEC_F32, 2, 4), "HALF2": (DEC_HALF, 2, 2)},
}


def format_info(semantic, name):
    table = FORMATS.get(semantic)
    if table is None or name not in table:
        raise ValueError("unsupported attribute %s/%s" % (semantic, name))
    decoder, components, width = table[name]
    return decoder, components, width


def encode_half(value):
    return struct.pack("<e", value)


def octahedral_encode(x, y, z):
    length = abs(x) + abs(y) + abs(z)
    if length <= 1e-20:
        return 0, 0
    x /= length
    y /= length
    z /= length

    if z < 0.0:
        sx = 1.0 if x >= 0.0 else -1.0
        sy = 1.0 if y >= 0.0 else -1.0
        oct_x = (1.0 - abs(y)) * sx
        oct_y = (1.0 - abs(x)) * sy
    else:
        oct_x, oct_y = x, y

    return (
        max(-32767, min(32767, int(round(max(-1.0, min(1.0, oct_x)) * 32767.0)))),
        max(-32767, min(32767, int(round(max(-1.0, min(1.0, oct_y)) * 32767.0)))),
    )


def octahedral_decode(ix, iy):
    import math

    x = ix / 32767.0
    y = iy / 32767.0
    z = 1.0 - abs(x) - abs(y)

    if z < 0.0:
        sx = 1.0 if x >= 0.0 else -1.0
        sy = 1.0 if y >= 0.0 else -1.0
        # Unwrap with the original pair: both components use abs() of the other.
        x, y = (1.0 - abs(y)) * sx, (1.0 - abs(x)) * sy

    length = math.sqrt(x * x + y * y + z * z)
    if length <= 1e-20:
        return 0.0, 0.0, 1.0
    return x / length, y / length, z / length


# ---------------------------------------------------------------- source model


class Material(object):
    def __init__(self, name):
        self.name = name
        self.base_color = [1.0, 1.0, 1.0, 1.0]
        self.reflection_color = [0.04, 0.04, 0.04]
        self.metallic = 0.0
        self.roughness = 0.5
        self.normal_scale = 1.0
        self.ior = 0.0
        self.alpha_mode = "opaque"
        self.alpha_cutoff = 0.5
        self.double_sided = False
        self.albedo_path = ""
        self.normal_path = ""
        self.orm_path = ""

    def to_json(self, texture_indices):
        payload = {
            "name": self.name,
            "baseColor": _rounded(self.base_color),
            "reflectionColor": _rounded(self.reflection_color),
            "metallic": _rounded_num(self.metallic),
            "roughness": _rounded_num(self.roughness),
            "normalScale": _rounded_num(self.normal_scale),
            "ior": _rounded_num(self.ior),
            "alphaMode": self.alpha_mode,
            "alphaCutoff": _rounded_num(self.alpha_cutoff),
            "doubleSided": self.double_sided,
        }
        textures = {}
        for role in ("albedo", "normal", "orm"):
            index = texture_indices.get(role)
            if index is not None:
                textures[role] = index
        if textures:
            payload["textures"] = textures
        return payload


class SourceMesh(object):
    def __init__(self):
        self.name = ""
        self.positions = []
        self.normals = []
        self.uvs = []
        self.indices = []
        self.submeshes = []
        self.materials = []
        self.has_normals = False
        self.has_uvs = False
        self.textures = []  # list of dicts: name, width, height, rgba, hash, role, colorSpace, container, data


def _rounded(values, digits=6):
    return [round(float(v), digits) + 0.0 for v in values]


def _rounded_num(value, digits=6):
    return round(float(value), digits) + 0.0


def parse_mtl(path, materials):
    current = None

    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        for raw_line in handle:
            line = raw_line.strip()

            if not line or line.startswith("#"):
                continue

            parts = line.split()
            keyword = parts[0]

            if keyword == "newmtl":
                current = Material(" ".join(parts[1:]))
                materials.append(current)
            elif current is None:
                continue
            elif keyword == "Kd" and len(parts) >= 4:
                current.base_color = [float(parts[1]), float(parts[2]), float(parts[3]), 1.0]
            elif keyword == "Ks" and len(parts) >= 4:
                current.reflection_color = [float(parts[1]), float(parts[2]), float(parts[3])]
            elif keyword == "d" and len(parts) >= 2:
                current.base_color[3] *= float(parts[1])
            elif keyword == "Tr" and len(parts) >= 2:
                current.base_color[3] *= 1.0 - float(parts[1])
            elif keyword == "map_Kd":
                current.albedo_path = " ".join(parts[1:])
            elif keyword in ("map_Bump", "map_bump", "bump", "norm"):
                current.normal_path = " ".join(parts[1:])

    for material in materials:
        if material.base_color[3] < 0.999:
            material.alpha_mode = "blend"


def apply_pbr_sidecar(path, materials):
    """Mirror of ModelLoader::applyPbrSidecar so both readers agree exactly."""
    if not os.path.isfile(path):
        return

    directory = os.path.dirname(path)
    by_name = {material.name: material for material in materials}

    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        for raw_line in handle:
            line = raw_line.strip()

            if not line or line.startswith("#"):
                continue

            parts = line.split()

            if not parts:
                continue

            material = by_name.get(parts[0])

            if material is None:
                sys.stderr.write("egm_pack: PBR sidecar material not found: %s\n" % parts[0])
                continue

            for assignment in parts[1:]:
                if "=" not in assignment:
                    continue

                key, value = assignment.split("=", 1)

                if key in ("albedo", "normal", "orm"):
                    resolved = os.path.join(directory, value)

                    if os.path.isfile(resolved):
                        setattr(material, "%s_path" % key, resolved)
                    else:
                        sys.stderr.write("egm_pack: texture not found: %s\n" % resolved)
                elif key == "metallic":
                    material.metallic = float(value)
                elif key == "roughness":
                    material.roughness = float(value)
                elif key == "normalScale":
                    material.normal_scale = float(value)
                elif key == "alpha":
                    alpha = float(value)
                    material.base_color[3] = alpha
                    material.alpha_mode = "blend" if alpha < 0.999 else "opaque"
                elif key == "ior":
                    material.ior = float(value)
                elif key == "reflection":
                    components = [float(part) for part in value.split(",") if part]

                    if len(components) == 3:
                        material.reflection_color = components


def parse_obj(path):
    """Parse an OBJ/MTL/PBR trio into a SourceMesh with indexed triangles."""
    directory = os.path.dirname(os.path.abspath(path))
    positions = []
    normals = []
    uvs = []
    faces = []  # (v0,v1,v2, material)
    materials = []
    material_by_name = {}
    current_material = ""

    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        for raw_line in handle:
            line = raw_line.strip()

            if not line or line.startswith("#"):
                continue

            parts = line.split()
            keyword = parts[0]

            if keyword == "v" and len(parts) >= 4:
                positions.append((float(parts[1]), float(parts[2]), float(parts[3])))
            elif keyword == "vn" and len(parts) >= 4:
                normals.append((float(parts[1]), float(parts[2]), float(parts[3])))
            elif keyword == "vt" and len(parts) >= 3:
                uvs.append((float(parts[1]), float(parts[2])))
            elif keyword == "mtllib" and len(parts) >= 2:
                mtl_path = os.path.join(directory, " ".join(parts[1:]))

                if os.path.isfile(mtl_path):
                    parse_mtl(mtl_path, materials)
                    material_by_name = {material.name: material for material in materials}
                else:
                    sys.stderr.write("egm_pack: MTL not found: %s\n" % mtl_path)
            elif keyword == "usemtl":
                current_material = " ".join(parts[1:])
            elif keyword == "f" and len(parts) >= 4:
                corners = []

                for token in parts[1:]:
                    fields = token.split("/")
                    vertex_index = int(fields[0])
                    texcoord_index = int(fields[1]) if len(fields) > 1 and fields[1] else 0
                    normal_index = int(fields[2]) if len(fields) > 2 and fields[2] else 0

                    if vertex_index < 0:
                        vertex_index = len(positions) + vertex_index
                    else:
                        vertex_index -= 1

                    if texcoord_index > 0:
                        texcoord_index -= 1
                    elif texcoord_index < 0:
                        texcoord_index = len(uvs) + texcoord_index
                    else:
                        texcoord_index = -1

                    if normal_index > 0:
                        normal_index -= 1
                    elif normal_index < 0:
                        normal_index = len(normals) + normal_index
                    else:
                        normal_index = -1

                    corners.append((vertex_index, texcoord_index, normal_index))

                for index in range(1, len(corners) - 1):
                    faces.append(
                        (
                            corners[0],
                            corners[index],
                            corners[index + 1],
                            current_material,
                        )
                    )

    if not positions or not faces:
        raise ValueError("OBJ contains no geometry: %s" % path)

    sidecar = os.path.splitext(path)[0] + ".pbr"
    apply_pbr_sidecar(sidecar, materials)

    if not materials:
        materials.append(Material("default"))
        material_by_name = {"": materials[0]}

    # Resolve material names to stable indices; unknown names append a material.
    material_indices = {}
    for index, material in enumerate(materials):
        material_indices[material.name] = index

    for name in sorted({face[3] for face in faces}):
        if name not in material_indices:
            material = Material(name or ("material_%d" % len(materials)))
            materials.append(material)
            material_indices[name] = len(materials) - 1

    # Split corners into a vertex array, de-duplicating by (v, vt, vn).
    vertex_lookup = {}
    mesh_positions = []
    mesh_normals = []
    mesh_uvs = []
    indices = []
    has_normals = True
    has_uvs = True

    for corner0, corner1, corner2, _ in faces:
        for corner in (corner0, corner1, corner2):
            key = corner

            if key not in vertex_lookup:
                vertex_lookup[key] = len(mesh_positions)
                mesh_positions.append(positions[corner[0]])

                if corner[2] >= 0:
                    mesh_normals.append(normals[corner[2]])
                else:
                    mesh_normals.append((0.0, 0.0, 0.0))
                    has_normals = False

                if corner[1] >= 0:
                    mesh_uvs.append(uvs[corner[1]])
                else:
                    mesh_uvs.append((0.0, 0.0))
                    has_uvs = False

            indices.append(vertex_lookup[key])

    if not has_normals:
        # The engine's Assimp path runs aiProcess_GenSmoothNormals, so generate
        # smooth normals here as well and always store them.
        mesh_normals = _smooth_normals(mesh_positions, indices)
        has_normals = True

    # Consecutive faces that share a material become one submesh range.
    submeshes = []
    face_count = 0
    face_material = None
    face_start = 0

    for face_index, face in enumerate(faces):
        material_name = face[3]

        if face_index == 0:
            face_material = material_name
            face_start = 0
        elif material_name != face_material:
            submeshes.append(
                {
                    "name": face_material or ("submesh_%d" % len(submeshes)),
                    "material": material_indices[face_material],
                    "firstIndex": face_start * 3,
                    "indexCount": (face_index - face_start) * 3,
                }
            )
            face_material = material_name
            face_start = face_index

        face_count += 1

    submeshes.append(
        {
            "name": face_material or ("submesh_%d" % len(submeshes)),
            "material": material_indices[face_material],
            "firstIndex": face_start * 3,
            "indexCount": (face_count - face_start) * 3,
        }
    )

    mesh = SourceMesh()
    mesh.name = os.path.splitext(os.path.basename(path))[0]
    mesh.positions = mesh_positions
    mesh.normals = mesh_normals
    mesh.uvs = mesh_uvs
    mesh.indices = indices
    mesh.submeshes = submeshes
    mesh.materials = materials
    mesh.has_normals = has_normals
    mesh.has_uvs = has_uvs

    unused = [m for m in materials if not any(s["material"] == materials.index(m) for s in submeshes)]

    for material in unused:
        sys.stderr.write("egm_pack: material unused by geometry: %s\n" % material.name)

    return mesh


def _smooth_normals(positions, indices):
    import math

    accumulated = [[0.0, 0.0, 0.0] for _ in positions]

    for index in range(0, len(indices), 3):
        a = positions[indices[index]]
        b = positions[indices[index + 1]]
        c = positions[indices[index + 2]]
        ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
        nx = uy * vz - uz * vy
        ny = uz * vx - ux * vz
        nz = ux * vy - uy * vx

        for corner in (indices[index], indices[index + 1], indices[index + 2]):
            accumulated[corner][0] += nx
            accumulated[corner][1] += ny
            accumulated[corner][2] += nz

    result = []
    for nx, ny, nz in accumulated:
        length = math.sqrt(nx * nx + ny * ny + nz * nz)
        result.append((nx / length, ny / length, nz / length) if length > 1e-20 else (0.0, 0.0, 1.0))
    return result


# ---------------------------------------------------------------- texture collection


def collect_textures(mesh, encoder):
    """Encode every unique texture once; return (texture list, role->index map)."""
    by_hash = {}
    textures = []
    material_texture_indices = []

    for material in mesh.materials:
        indices = {}

        for role, attribute, color_space in (
            ("albedo", "albedo_path", "srgb"),
            ("normal", "normal_path", "linear"),
            ("orm", "orm_path", "linear"),
        ):
            path = getattr(material, attribute)

            if not path:
                continue

            width, height, rgba = decode_image(path)

            if width > MAX_TEXTURE_DIMENSION or height > MAX_TEXTURE_DIMENSION:
                raise ValueError("texture too large: %s" % path)

            digest = sha256_hex(rgba)
            index = by_hash.get(digest)

            if index is None:
                png = encode_png(width, height, rgba, encoder)
                index = len(textures)
                by_hash[digest] = index
                textures.append(
                    {
                        "name": os.path.splitext(os.path.basename(path))[0],
                        "width": width,
                        "height": height,
                        "rgba": rgba,
                        "hash": "sha256:" + digest,
                        "role": role,
                        "colorSpace": color_space,
                        "container": "png",
                        "data": png,
                        "sourceBytes": os.path.getsize(path),
                    }
                )

            indices[role] = index

        material_texture_indices.append(indices)

    return textures, material_texture_indices


# ---------------------------------------------------------------- writer


def build_geometry_blob(mesh, quantize, uv_float=False):
    positions = mesh.positions
    count = len(positions)

    if quantize:
        minimum = [min(p[axis] for p in positions) for axis in range(3)]
        maximum = [max(p[axis] for p in positions) for axis in range(3)]
        scale = []
        bias = []

        for axis in range(3):
            extent = maximum[axis] - minimum[axis]

            if extent > 0.0:
                axis_scale = extent / 65535.0
                scale.append(axis_scale)
                bias.append(minimum[axis] + 32768.0 * axis_scale)
            else:
                scale.append(0.0)
                bias.append(minimum[axis])

        position_blob = bytearray()
        quantized = []

        for position in positions:
            values = []

            for axis in range(3):
                if scale[axis] > 0.0:
                    value = int(round((position[axis] - bias[axis]) / scale[axis]))
                    value = max(-32768, min(32767, value))
                else:
                    value = 0
                values.append(value)

            quantized.append(values)
            position_blob += struct.pack("<3h", *values)

        position_format = "I16x3"
        position_extra = {"scale": _rounded(scale, 9), "bias": _rounded(bias, 9)}
    else:
        position_blob = bytearray()
        position_extra = {}

        for position in positions:
            position_blob += struct.pack("<3f", *position)

        position_format = "F32x3"

    attributes = [
        {
            "semantic": "POSITION",
            "format": position_format,
            "offset": 0,
            "count": count,
        }
    ]
    attributes[0].update(position_extra)
    offset = len(position_blob)

    if mesh.has_normals:
        normal_blob = bytearray()

        for normal in mesh.normals:
            ix, iy = octahedral_encode(normal[0], normal[1], normal[2])
            normal_blob += struct.pack("<2h", ix, iy)

        offset = align(offset, 4)
        position_blob += b"\x00" * (offset - len(position_blob))
        attributes.append(
            {
                "semantic": "NORMAL",
                "format": "OCT16",
                "offset": offset,
                "count": count,
            }
        )
        offset += len(normal_blob)
        geometry = position_blob + normal_blob
    else:
        geometry = position_blob

    if mesh.has_uvs:
        uv_blob = bytearray()
        fallback = uv_float

        for uv in mesh.uvs:
            if abs(uv[0]) > 65504.0 or abs(uv[1]) > 65504.0:
                fallback = True
                break
            uv_blob += struct.pack("<2e", uv[0], uv[1])

        if fallback:
            uv_blob = bytearray()

            for uv in mesh.uvs:
                uv_blob += struct.pack("<2f", uv[0], uv[1])

            uv_format = "F32x2"
        else:
            uv_format = "HALF2"

        offset = align(len(geometry), 4)
        geometry += b"\x00" * (offset - len(geometry))
        attributes.append(
            {
                "semantic": "UV0",
                "format": uv_format,
                "offset": offset,
                "count": count,
            }
        )
        geometry += uv_blob

    return bytes(geometry), attributes


def build_index_blob(mesh):
    count = len(mesh.positions)

    if count <= 0xFFFF:
        index_type = "u16"
        blob = struct.pack("<%dH" % len(mesh.indices), *mesh.indices)
    else:
        index_type = "u32"
        blob = struct.pack("<%dI" % len(mesh.indices), *mesh.indices)

    return blob, index_type


def compress_chunk(codec, payload, level=9):
    if codec == CODEC_RAW or len(payload) < 128:
        return CODEC_RAW, payload

    if codec == CODEC_ZLIB:
        packed = zlib.compress(payload, level)
        return (CODEC_ZLIB, packed) if len(packed) < len(payload) else (CODEC_RAW, payload)

    raise ValueError("unsupported codec %d" % codec)


def write_egm(path, mesh, codec=CODEC_ZLIB, quantize=True, uv_float=False, encoder="auto",
              thumbnail=None, stats=None):
    if len(mesh.positions) > MAX_VERTICES:
        raise ValueError("too many vertices: %d" % len(mesh.positions))
    if len(mesh.indices) > MAX_INDICES:
        raise ValueError("too many indices: %d" % len(mesh.indices))

    textures, material_texture_indices = collect_textures(mesh, encoder)
    geometry, attributes = build_geometry_blob(mesh, quantize, uv_float)
    index_blob, index_type = build_index_blob(mesh)

    # Chunk indices are fixed before META is serialized: 0 META, 1 GEOM, 2 INDX,
    # then one TEXT chunk per unique texture, then an optional THMB.
    meta_index = 0
    geom_index = 1
    index_index = 2
    texture_base = 3
    thumbnail_index = texture_base + len(textures) if thumbnail else None

    minimum = [min(p[axis] for p in mesh.positions) for axis in range(3)]
    maximum = [max(p[axis] for p in mesh.positions) for axis in range(3)]

    meta = {
        "format": "EngineG.Model",
        "version": 1,
        "name": mesh.name,
        "generator": "egm_pack.py 1.0",
        "bounds": {
            "min": _rounded(minimum, 9),
            "max": _rounded(maximum, 9),
        },
        "meshes": [
            {
                "name": mesh.name,
                "geomChunk": geom_index,
                "indexChunk": index_index,
                "vertexCount": len(mesh.positions),
                "indexCount": len(mesh.indices),
                "indexType": index_type,
                "attributes": attributes,
                "submeshes": mesh.submeshes,
            }
        ],
        "materials": [
            material.to_json(material_texture_indices[index])
            for index, material in enumerate(mesh.materials)
        ],
        "textures": [
            {
                "name": texture["name"],
                "chunk": texture_base + index,
                "container": texture["container"],
                "colorSpace": texture["colorSpace"],
                "role": texture["role"],
                "hash": texture["hash"],
                "width": texture["width"],
                "height": texture["height"],
            }
            for index, texture in enumerate(textures)
        ],
        "nodes": [
            {
                "name": mesh.name,
                "mesh": 0,
                "parent": -1,
                "translation": [0.0, 0.0, 0.0],
                "rotation": [0.0, 0.0, 0.0, 1.0],
                "scale": [1.0, 1.0, 1.0],
                "children": [],
            }
        ],
    }

    meta_payload = json.dumps(meta, indent=2, ensure_ascii=False, sort_keys=False).encode("utf-8")

    chunks = []
    chunks.append((CHUNK_META, compress_chunk(codec, meta_payload)))
    chunks.append((CHUNK_GEOM, compress_chunk(codec, geometry)))
    chunks.append((CHUNK_INDX, compress_chunk(codec, index_blob)))

    for texture in textures:
        chunks.append((CHUNK_TEXT, (CODEC_RAW, texture["data"])))

    if thumbnail:
        chunks.append((CHUNK_THMB, (CODEC_RAW, thumbnail)))

    for entry in chunks:
        if len(entry[1][1]) > MAX_CHUNK_BYTES:
            raise ValueError("chunk exceeds the size limit")

    flags = 0

    if any(entry[1][0] != CODEC_RAW for entry in chunks):
        flags |= FLAG_COMPRESSED
    if thumbnail:
        flags |= FLAG_THUMBNAIL
    flags |= FLAG_NODES

    table_size = CHUNK_ENTRY_SIZE * len(chunks)
    offset = align(HEADER_SIZE + table_size)
    entries = []
    payloads = []

    for chunk_type, (chunk_codec, payload) in chunks:
        payloads.append(payload)
        entries.append(
            {
                "type": chunk_type,
                "codec": chunk_codec,
                "offset": offset,
                "stored": len(payload),
                "raw": len(payload),
                "crc32": zlib.crc32(payload) & 0xFFFFFFFF,
            }
        )
        offset = align(offset + len(payload))

    # Raw sizes come from the chunk payloads before compression.
    raw_sizes = [len(meta_payload), len(geometry), len(index_blob)]
    raw_sizes += [len(texture["data"]) for texture in textures]
    if thumbnail:
        raw_sizes.append(len(thumbnail))
    for entry, raw_size in zip(entries, raw_sizes):
        entry["raw"] = raw_size

    file_size = offset
    content_digest = hashlib.sha256()

    for payload in payloads:
        content_digest.update(payload)

    content_hash = struct.unpack("<Q", content_digest.digest()[:8])[0]

    header = struct.pack(
        "<4sHHHHIQQQQQQ",
        MAGIC,
        MAJOR,
        MINOR,
        HEADER_SIZE,
        flags,
        len(chunks),
        file_size,
        0,
        content_hash,
        0,
        0,
        0,
    )

    out = bytearray(header)

    for entry in entries:
        out += struct.pack(
            "<IIQQQII",
            entry["type"],
            entry["codec"],
            entry["offset"],
            entry["stored"],
            entry["raw"],
            entry["crc32"],
            0,
        )

    for entry, payload in zip(entries, payloads):
        out += b"\x00" * (entry["offset"] - len(out))
        out += payload

    out += b"\x00" * (file_size - len(out))

    temporary = path + ".tmp"

    with open(temporary, "wb") as handle:
        handle.write(out)

    os.replace(temporary, path)

    if stats is not None:
        stats.update(
            {
                "entries": entries,
                "fileSize": file_size,
                "textures": textures,
                "meta": meta,
                "geometryBytes": len(geometry),
                "indexBytes": len(index_blob),
                "attributes": attributes,
                "indexType": index_type,
                "quantized": quantize,
                "codec": codec,
                "thumbnail": bool(thumbnail),
            }
        )

    return stats


# ---------------------------------------------------------------- reader


class EgmFile(object):
    def __init__(self, path):
        self.path = path

        with open(path, "rb") as handle:
            self.data = handle.read()

        self.header = self._parse_header()

        if self.header["magic"] != MAGIC:
            raise ValueError("bad magic %r" % self.header["magic"])
        if self.header["major"] != MAJOR:
            raise ValueError("unsupported major version %d" % self.header["major"])
        if self.header["headerSize"] < HEADER_SIZE:
            raise ValueError("bad header size %d" % self.header["headerSize"])
        if self.header["fileSize"] != len(self.data):
            raise ValueError(
                "file size mismatch: header %d, actual %d"
                % (self.header["fileSize"], len(self.data))
            )

        self.entries = self._parse_table()
        self.meta_index = next(
            (entry["index"] for entry in self.entries if entry["type"] == CHUNK_META), None
        )

        if self.meta_index is None:
            raise ValueError("no META chunk")

        self.meta = json.loads(self.payload(self.meta_index))

    def _parse_header(self):
        fields = struct.unpack_from("<4sHHHHIQQQQQQ", self.data, 0)
        keys = (
            "magic",
            "major",
            "minor",
            "headerSize",
            "flags",
            "chunkCount",
            "fileSize",
            "stringTableOffset",
            "contentHash",
            "reserved0",
            "reserved1",
            "reserved2",
        )
        return dict(zip(keys, fields))

    def _parse_table(self):
        entries = []
        offset = self.header["headerSize"]

        for index in range(self.header["chunkCount"]):
            position = offset + index * CHUNK_ENTRY_SIZE

            if position + CHUNK_ENTRY_SIZE > len(self.data):
                raise ValueError("chunk table is truncated")

            (
                chunk_type,
                codec,
                chunk_offset,
                stored,
                raw,
                crc,
                reserved,
            ) = struct.unpack_from("<IIQQQII", self.data, position)

            if chunk_offset + stored > len(self.data):
                raise ValueError("chunk %d exceeds the file size" % index)
            if raw > MAX_CHUNK_BYTES or stored > MAX_CHUNK_BYTES:
                raise ValueError("chunk %d is too large" % index)

            entries.append(
                {
                    "index": index,
                    "type": chunk_type,
                    "name": CHUNK_NAMES.get(chunk_type, "0x%08X" % chunk_type),
                    "codec": codec,
                    "offset": chunk_offset,
                    "stored": stored,
                    "raw": raw,
                    "crc32": crc,
                    "reserved": reserved,
                }
            )

        return entries

    def payload(self, index):
        entry = self.entries[index]
        blob = self.data[entry["offset"]:entry["offset"] + entry["stored"]]

        if zlib.crc32(blob) & 0xFFFFFFFF != entry["crc32"]:
            raise ValueError("CRC mismatch in chunk %d (%s)" % (index, entry["name"]))

        if entry["codec"] == CODEC_RAW:
            out = blob
        elif entry["codec"] == CODEC_ZLIB:
            out = zlib.decompress(blob)
        else:
            raise ValueError("unsupported codec %d in chunk %d" % (entry["codec"], index))

        if len(out) != entry["raw"]:
            raise ValueError(
                "chunk %d size mismatch: header %d, decoded %d" % (index, entry["raw"], len(out))
            )

        return out

    def geometry(self, mesh_index=0):
        """Decode a mesh into (positions, normals, uvs, indices, attributes)."""
        entry = self.meta["meshes"][mesh_index]
        blob = self.payload(entry["geomChunk"])
        index_blob = self.payload(entry["indexChunk"])
        vertex_count = entry["vertexCount"]
        index_count = entry["indexCount"]
        attributes = entry["attributes"]
        by_semantic = {attribute["semantic"]: attribute for attribute in attributes}

        positions = []
        normals = None
        uvs = None

        position_attribute = by_semantic.get("POSITION")

        if position_attribute is None:
            raise ValueError("mesh %d has no POSITION attribute" % mesh_index)

        decoder, components, width = format_info("POSITION", position_attribute["format"])
        base = position_attribute["offset"]
        scale = position_attribute.get("scale")
        bias = position_attribute.get("bias")

        if base + vertex_count * components * width > len(blob):
            raise ValueError("POSITION attribute exceeds the GEOM chunk")

        for vertex in range(vertex_count):
            offset = base + vertex * components * width

            if decoder == DEC_I16:
                values = struct.unpack_from("<3h", blob, offset)
                if scale is None or bias is None:
                    raise ValueError("I16x3 positions require scale/bias")
                positions.append(
                    tuple(values[axis] * scale[axis] + bias[axis] for axis in range(3))
                )
            elif decoder == DEC_F32:
                positions.append(struct.unpack_from("<3f", blob, offset))
            else:
                raise ValueError("unsupported position format")

        normal_attribute = by_semantic.get("NORMAL")

        if normal_attribute is not None:
            decoder, components, width = format_info("NORMAL", normal_attribute["format"])

            if decoder == DEC_I16 and components == 2:
                base = normal_attribute["offset"]
                normals = []

                if base + vertex_count * 4 > len(blob):
                    raise ValueError("NORMAL attribute exceeds the GEOM chunk")

                for vertex in range(vertex_count):
                    ix, iy = struct.unpack_from("<2h", blob, base + vertex * 4)
                    normals.append(octahedral_decode(ix, iy))
            elif decoder == DEC_F32:
                base = normal_attribute["offset"]
                normals = [
                    struct.unpack_from("<3f", blob, base + vertex * 12)
                    for vertex in range(vertex_count)
                ]
            else:
                raise ValueError("unsupported normal format")

        uv_attribute = by_semantic.get("UV0")

        if uv_attribute is not None:
            decoder, components, width = format_info("UV0", uv_attribute["format"])
            base = uv_attribute["offset"]
            uvs = []

            if decoder == DEC_HALF:
                if base + vertex_count * 4 > len(blob):
                    raise ValueError("UV0 attribute exceeds the GEOM chunk")

                for vertex in range(vertex_count):
                    uvs.append(struct.unpack_from("<2e", blob, base + vertex * 4))
            elif decoder == DEC_F32:
                uvs = [
                    struct.unpack_from("<2f", blob, base + vertex * 8)
                    for vertex in range(vertex_count)
                ]
            else:
                raise ValueError("unsupported uv format")

        index_type = entry["indexType"]

        if index_type == "u16":
            indices = list(struct.unpack_from("<%dH" % index_count, index_blob, 0))
        elif index_type == "u32":
            indices = list(struct.unpack_from("<%dI" % index_count, index_blob, 0))
        else:
            raise ValueError("unsupported index type %r" % index_type)

        if index_count * (2 if index_type == "u16" else 4) != len(index_blob):
            raise ValueError("index chunk size does not match indexCount")

        for index in indices:
            if index >= vertex_count:
                raise ValueError("index %d out of range" % index)

        return positions, normals, uvs, indices

    def texture(self, index):
        entry = self.meta["textures"][index]
        return decode_png(self.payload(entry["chunk"]))


# ---------------------------------------------------------------- reporting


def format_bytes(value):
    if value >= 1024 * 1024:
        return "%.2f MB" % (value / float(1024 * 1024))
    if value >= 1024:
        return "%.1f KB" % (value / 1024.0)
    return "%d B" % value


def print_stats(path, stats, source_bytes=None):
    entries = stats["entries"]
    file_size = stats["fileSize"]

    print("")
    print("  %-4s %-6s %-5s %-10s %12s %12s %10s" % ("#", "type", "codec", "offset", "stored", "raw", "crc32"))
    print("  " + "-" * 78)

    for entry in entries:
        print(
            "  %-4d %-6s %-5s %-10d %12s %12s %10s"
            % (
                entries.index(entry),
                CHUNK_NAMES.get(entry["type"], "?"),
                CODEC_NAMES.get(entry["codec"], str(entry["codec"])),
                entry["offset"],
                format_bytes(entry["stored"]),
                format_bytes(entry["raw"]),
                "%08x" % entry["crc32"],
            )
        )

    print("  " + "-" * 78)
    print("  file:        %s" % path)
    print("  size:        %s (%d bytes)" % (format_bytes(file_size), file_size))

    if source_bytes:
        print(
            "  source:      %s -> %.1f%% of the original"
            % (format_bytes(source_bytes), 100.0 * file_size / source_bytes)
        )

    attributes = stats["attributes"]
    vertex_bytes = sum(
        format_info(attribute["semantic"], attribute["format"])[1]
        * format_info(attribute["semantic"], attribute["format"])[2]
        for attribute in attributes
    )
    print(
        "  vertices:    %d (%d bytes/vertex: %s)"
        % (
            stats["meta"]["meshes"][0]["vertexCount"],
            vertex_bytes,
            ", ".join("%s/%s" % (a["semantic"], a["format"]) for a in attributes),
        )
    )
    print(
        "  indices:     %d (%s)"
        % (stats["meta"]["meshes"][0]["indexCount"], stats["indexType"])
    )
    print(
        "  textures:    %d unique, %s"
        % (
            len(stats["textures"]),
            format_bytes(sum(len(texture["data"]) for texture in stats["textures"])),
        )
    )
    print("  materials:   %d" % len(stats["meta"]["materials"]))
    print("  nodes:       %d" % len(stats["meta"]["nodes"]))


def print_info(path):
    egm = EgmFile(path)
    header = egm.header

    print("file:    %s" % path)
    print("size:    %s (%d bytes)" % (format_bytes(len(egm.data)), len(egm.data)))
    print(
        "header:  %s version %d.%d, headerSize %d, flags 0x%04x, chunks %d, contentHash %016x"
        % (
            header["magic"].decode("ascii"),
            header["major"],
            header["minor"],
            header["headerSize"],
            header["flags"],
            header["chunkCount"],
            header["contentHash"],
        )
    )
    print("")
    print("  %-4s %-6s %-5s %-10s %12s %12s %10s" % ("#", "type", "codec", "offset", "stored", "raw", "crc32"))
    print("  " + "-" * 78)

    for entry in egm.entries:
        print(
            "  %-4d %-6s %-5s %-10d %12s %12s %10x"
            % (
                entry["index"],
                entry["name"],
                CODEC_NAMES.get(entry["codec"], str(entry["codec"])),
                entry["offset"],
                format_bytes(entry["stored"]),
                format_bytes(entry["raw"]),
                entry["crc32"],
            )
        )

    print("  " + "-" * 78)
    meta = egm.meta

    for mesh_index, mesh in enumerate(meta["meshes"]):
        positions, normals, uvs, indices = egm.geometry(mesh_index)
        print(
            "mesh %d %r: %d vertices, %d indices, %d submeshes"
            % (mesh_index, mesh["name"], len(positions), len(indices), len(mesh["submeshes"]))
        )
        print(
            "  attributes: %s"
            % ", ".join(
                "%s/%s@%d" % (a["semantic"], a["format"], a["offset"]) for a in mesh["attributes"]
            )
        )

    print("bounds:  %s .. %s" % (meta["bounds"]["min"], meta["bounds"]["max"]))
    print("materials: %d" % len(meta["materials"]))

    for index, material in enumerate(meta["materials"]):
        textures = material.get("textures", {})
        print(
            "  [%d] %-10s alpha=%-6s baseColor=%s textures=%s"
            % (index, material["name"], material["alphaMode"], material["baseColor"], textures)
        )

    print("textures: %d" % len(meta["textures"]))

    for index, texture in enumerate(meta["textures"]):
        print(
            "  [%d] %-24s %dx%d %-6s %-4s %s"
            % (
                index,
                texture["name"],
                texture["width"],
                texture["height"],
                texture["colorSpace"],
                texture["role"],
                texture["hash"][:19],
            )
        )

    print("nodes: %d" % len(meta["nodes"]))

    for index, node in enumerate(meta["nodes"]):
        print("  [%d] %r mesh=%s parent=%s" % (index, node["name"], node["mesh"], node["parent"]))


def verify(path, mesh, textures, attributes, index_type, quantized):
    """Reload the written file and compare it against the source model."""
    egm = EgmFile(path)
    positions, normals, uvs, indices = egm.geometry(0)
    errors = []

    if len(positions) != len(mesh.positions):
        errors.append("vertex count %d != %d" % (len(positions), len(mesh.positions)))
    if indices != mesh.indices:
        errors.append("index buffer differs")

    position_error = 0.0

    for index, position in enumerate(positions):
        source = mesh.positions[index]
        for axis in range(3):
            position_error = max(position_error, abs(position[axis] - source[axis]))

    tolerance = 1e-4 if quantized else 1e-6

    if position_error > tolerance:
        errors.append("position error %g exceeds %g" % (position_error, tolerance))

    normal_error = 0.0

    if normals is not None:
        for index, normal in enumerate(normals):
            source = mesh.normals[index]
            dot = sum(normal[axis] * source[axis] for axis in range(3))
            normal_error = max(normal_error, 1.0 - dot)

    if normals is not None and normal_error > 1e-3:
        errors.append("normal error %g exceeds 1e-3" % normal_error)

    uv_error = 0.0

    if uvs is not None:
        for index, uv in enumerate(uvs):
            source = mesh.uvs[index]
            for axis in range(2):
                uv_error = max(uv_error, abs(uv[axis] - source[axis]))

    if uvs is not None and uv_error > 1e-3:
        errors.append("uv error %g exceeds 1e-3" % uv_error)

    meta = egm.meta

    if len(meta["materials"]) != len(mesh.materials):
        errors.append("material count differs")

    next_index = 0

    for submesh in meta["meshes"][0]["submeshes"]:
        if submesh["firstIndex"] != next_index:
            errors.append("submesh ranges are not contiguous")
            break

        next_index += submesh["indexCount"]

    if next_index != len(indices):
        errors.append("submesh ranges do not cover every index")

    for index, material in enumerate(mesh.materials):
        parsed = meta["materials"][index]

        if parsed["alphaMode"] != material.alpha_mode:
            errors.append("material %s alphaMode differs" % material.name)

        for key, source in (
            ("baseColor", material.base_color),
            ("reflectionColor", material.reflection_color),
        ):
            values = parsed[key]
            for axis in range(len(source)):
                if abs(values[axis] - source[axis]) > 1e-6:
                    errors.append("material %s %s[%d] differs" % (material.name, key, axis))

    for index, texture in enumerate(meta["textures"]):
        width, height, rgba = egm.texture(index)

        if "sha256:" + sha256_hex(rgba) != texture["hash"]:
            errors.append("texture %s pixels differ" % texture["name"])
        if (width, height) != (texture["width"], texture["height"]):
            errors.append("texture %s size differs" % texture["name"])

    print("")
    print("verify: %s" % path)
    print("  vertices     %d" % len(positions))
    print("  indices      %d (%s)" % (len(indices), index_type))
    print("  position err %.3g m%s" % (position_error, " (quantized)" if quantized else ""))
    print("  normal err   %.3g (1-dot)" % normal_error)
    print("  uv err       %.3g" % uv_error)
    print("  textures     %d" % len(meta["textures"]))

    if errors:
        print("")
        for error in errors:
            print("  FAIL: %s" % error)
        return False

    print("  result: OK")
    return True


# ---------------------------------------------------------------- main


def resolve_sidecar_size(path):
    """Size of the OBJ/MTL/PBR trio plus every texture it references."""
    directory = os.path.dirname(os.path.abspath(path))
    total = os.path.getsize(path)
    stem = os.path.splitext(path)[0]

    for suffix in (".mtl", ".pbr"):
        candidate = stem + suffix

        if os.path.isfile(candidate):
            total += os.path.getsize(candidate)

    try:
        mesh = parse_obj(path)
    except ValueError:
        return total

    seen = set()

    for material in mesh.materials:
        for attribute in ("albedo_path", "normal_path", "orm_path"):
            texture_path = getattr(material, attribute)

            if texture_path and texture_path not in seen and os.path.isfile(texture_path):
                seen.add(texture_path)
                total += os.path.getsize(texture_path)

    return total


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Package a model into a single .egm (EngineG Model) file."
    )
    parser.add_argument("input", help="source model (.obj) or, with --info, an .egm file")
    parser.add_argument("-o", "--output", help="output .egm path (default: next to the input)")
    parser.add_argument("--name", help="override the model name stored in META")
    parser.add_argument(
        "--compress",
        choices=("auto", "raw", "zlib"),
        default="auto",
        help="chunk compression for META/GEOM/INDX (default: zlib)",
    )
    parser.add_argument(
        "--f32", action="store_true", help="store positions as F32x3 instead of quantized I16x3"
    )
    parser.add_argument(
        "--f32-uv", action="store_true", help="store UV0 as F32x2 instead of HALF2"
    )
    parser.add_argument(
        "--encoder",
        choices=("auto", "pillow", "raw"),
        default="auto",
        help="PNG encoder: auto uses Pillow when importable",
    )
    parser.add_argument("--thumb", help="PNG file embedded as the THMB chunk")
    parser.add_argument("--verify", action="store_true", help="reload the file and compare")
    parser.add_argument("--info", action="store_true", help="print the contents of an .egm file")
    parser.add_argument("--quiet", action="store_true", help="only print errors")
    args = parser.parse_args(argv)

    if args.info:
        print_info(args.input)
        return 0

    source = args.input

    if not os.path.isfile(source):
        parser.error("input file not found: %s" % source)

    extension = os.path.splitext(source)[1].lower()

    if extension != ".obj":
        parser.error("unsupported input format %r (expected .obj)" % extension)

    output = args.output or (os.path.splitext(source)[0] + ".egm")

    mesh = parse_obj(source)

    if args.name:
        mesh.name = args.name

    if args.compress == "raw":
        codec = CODEC_RAW
    elif args.compress == "zlib":
        codec = CODEC_ZLIB
    else:
        codec = CODEC_ZLIB

    thumbnail = None

    if args.thumb:
        with open(args.thumb, "rb") as handle:
            thumbnail = handle.read()

        if thumbnail[:8] != _PNG_SIGNATURE:
            parser.error("--thumb must be a PNG file")

    stats = {}
    write_egm(
        output,
        mesh,
        codec=codec,
        quantize=not args.f32,
        uv_float=args.f32_uv,
        encoder=args.encoder,
        thumbnail=thumbnail,
        stats=stats,
    )

    source_bytes = resolve_sidecar_size(source)

    if not args.quiet:
        print_stats(output, stats, source_bytes)

    if args.verify:
        if not verify(
            output,
            mesh,
            stats["textures"],
            stats["attributes"],
            stats["indexType"],
            stats["quantized"],
        ):
            return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
