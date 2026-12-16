#!/usr/bin/env python3
"""Generate small skinned glTF test models for the animation system.

Creates:
    assets/models/tests/bend.gltf
    assets/models/tests/bend_blend.gltf
    assets/models/tests/many_bones.gltf

bend.gltf has a two-bone strip with two clips. many_bones.gltf has 1100 flat
joints, two JOINTS/WEIGHTS sets (8 influences per vertex) and one clip, used to
verify that no 1024-bone or 4-influence limits are applied.
"""

import base64
import json
import math
import os
import struct


class Builder:
    def __init__(self):
        self.buffer = bytearray()
        self.views = []
        self.accessors = []

    def _align(self):
        while len(self.buffer) % 4:
            self.buffer.append(0)

    def add_view(self, data, target=None):
        self._align()
        offset = len(self.buffer)
        self.buffer.extend(data)
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(data)}
        if target is not None:
            view["target"] = target
        self.views.append(view)
        return len(self.views) - 1

    def add_accessor(self, view, component_type, count, kind, minimum=None, maximum=None):
        accessor = {
            "bufferView": view,
            "componentType": component_type,
            "count": count,
            "type": kind,
        }
        if minimum is not None:
            accessor["min"] = minimum
        if maximum is not None:
            accessor["max"] = maximum
        self.accessors.append(accessor)
        return len(self.accessors) - 1

    def finish(self, gltf):
        gltf["buffers"] = [
            {
                "byteLength": len(self.buffer),
                "uri": "data:application/octet-stream;base64,"
                + base64.b64encode(bytes(self.buffer)).decode("ascii"),
            }
        ]
        gltf["bufferViews"] = self.views
        gltf["accessors"] = self.accessors
        return gltf


FLOAT = 5126
USHORT = 5123


def add_vec3_accessor(b, values, target=34962, bounds=False):
    data = b"".join(struct.pack("<3f", *value) for value in values)
    view = b.add_view(data, target)
    minimum = maximum = None
    if bounds:
        minimum = [min(v[i] for v in values) for i in range(3)]
        maximum = [max(v[i] for v in values) for i in range(3)]
    return b.add_accessor(view, FLOAT, len(values), "VEC3", minimum, maximum)


def add_vec2_accessor(b, values, target=34962):
    data = b"".join(struct.pack("<2f", *value) for value in values)
    view = b.add_view(data, target)
    return b.add_accessor(view, FLOAT, len(values), "VEC2")


def add_vec4_float_accessor(b, values):
    data = b"".join(struct.pack("<4f", *value) for value in values)
    view = b.add_view(data, 34962)
    return b.add_accessor(view, FLOAT, len(values), "VEC4")


def add_vec4_ushort_accessor(b, values):
    data = b"".join(struct.pack("<4H", *value) for value in values)
    view = b.add_view(data, 34962)
    return b.add_accessor(view, USHORT, len(values), "VEC4")


def add_indices(b, indices):
    data = b"".join(struct.pack("<H", index) for index in indices)
    view = b.add_view(data, 34963)
    return b.add_accessor(view, USHORT, len(indices), "SCALAR")


def add_mat4_accessor(b, matrices):
    data = b"".join(struct.pack("<16f", *matrix) for matrix in matrices)
    view = b.add_view(data)
    return b.add_accessor(view, FLOAT, len(matrices), "MAT4")


def add_scalar_accessor(b, values):
    data = b"".join(struct.pack("<f", value) for value in values)
    view = b.add_view(data)
    return b.add_accessor(view, FLOAT, len(values), "SCALAR", [min(values)], [max(values)])


def add_rotation_accessor(b, values):
    data = b"".join(struct.pack("<4f", *value) for value in values)
    view = b.add_view(data)
    return b.add_accessor(view, FLOAT, len(values), "VEC4")


def add_translation_accessor(b, values):
    data = b"".join(struct.pack("<3f", *value) for value in values)
    view = b.add_view(data)
    return b.add_accessor(view, FLOAT, len(values), "VEC3")


def material(blend=False):
    result = {
        "name": "TestMat",
        "pbrMetallicRoughness": {
            "baseColorFactor": [0.18, 0.55, 0.85, 0.45 if blend else 1.0],
            "metallicFactor": 0.05,
            "roughnessFactor": 0.55,
        },
        "doubleSided": True,
    }
    if blend:
        result["alphaMode"] = "BLEND"
    return result


def make_bend(blend=False):
    b = Builder()
    positions = [
        (-0.6, 0.0, 0.0),
        (0.6, 0.0, 0.0),
        (-0.6, 1.0, 0.0),
        (0.6, 1.0, 0.0),
        (-0.6, 2.0, 0.0),
        (0.6, 2.0, 0.0),
    ]
    normals = [(0.0, 0.0, 1.0)] * 6
    joints = [
        (0, 0, 0, 0),
        (0, 0, 0, 0),
        (0, 1, 0, 0),
        (0, 1, 0, 0),
        (1, 0, 0, 0),
        (1, 0, 0, 0),
    ]
    weights = [
        (1.0, 0.0, 0.0, 0.0),
        (1.0, 0.0, 0.0, 0.0),
        (0.5, 0.5, 0.0, 0.0),
        (0.5, 0.5, 0.0, 0.0),
        (0.0, 1.0, 0.0, 0.0),
        (0.0, 1.0, 0.0, 0.0),
    ]
    indices = [0, 2, 1, 1, 2, 3, 2, 4, 3, 3, 4, 5]

    pos_acc = add_vec3_accessor(b, positions, bounds=True)
    normal_acc = add_vec3_accessor(b, normals)
    joints_acc = add_vec4_ushort_accessor(b, joints)
    weights_acc = add_vec4_float_accessor(b, weights)
    index_acc = add_indices(b, indices)

    inverse_bind = [
        [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1],
        [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1],
    ]
    ibm_acc = add_mat4_accessor(b, inverse_bind)

    times_bend = [0.0, 1.0, 2.0]
    half = math.sin(math.radians(75.0) * 0.5)
    cos_half = math.cos(math.radians(75.0) * 0.5)
    bend_quats = [(0.0, 0.0, 0.0, 1.0), (0.0, 0.0, half, cos_half), (0.0, 0.0, 0.0, 1.0)]
    bend_time_acc = add_scalar_accessor(b, times_bend)
    bend_rot_acc = add_rotation_accessor(b, bend_quats)

    times_sway = [0.0, 0.75, 1.5]
    sway_values = [(0.0, 0.0, 0.0), (0.45, 0.0, 0.0), (0.0, 0.0, 0.0)]
    sway_time_acc = add_scalar_accessor(b, times_sway)
    sway_trans_acc = add_translation_accessor(b, sway_values)

    gltf = {
        "asset": {"version": "2.0", "generator": "generate_animation_test_models.py"},
        "scene": 0,
        "scenes": [{"nodes": [0, 1]}],
        "nodes": [
            {"name": "SkinnedMesh", "mesh": 0, "skin": 0},
            {"name": "RootBone", "children": [2]},
            {"name": "UpperBone", "translation": [0.0, 1.0, 0.0]},
        ],
        "skins": [
            {
                "name": "TestSkin",
                "joints": [1, 2],
                "skeleton": 1,
                "inverseBindMatrices": ibm_acc,
            }
        ],
        "meshes": [
            {
                "name": "Strip",
                "primitives": [
                    {
                        "attributes": {
                            "POSITION": pos_acc,
                            "NORMAL": normal_acc,
                            "JOINTS_0": joints_acc,
                            "WEIGHTS_0": weights_acc,
                        },
                        "indices": index_acc,
                        "material": 0,
                        "mode": 4,
                    }
                ],
            }
        ],
        "materials": [material(blend)],
        "animations": [
            {
                "name": "Bend",
                "channels": [
                    {"sampler": 0, "target": {"node": 2, "path": "rotation"}}
                ],
                "samplers": [
                    {"input": bend_time_acc, "output": bend_rot_acc, "interpolation": "LINEAR"}
                ],
            },
            {
                "name": "Sway",
                "channels": [
                    {"sampler": 0, "target": {"node": 2, "path": "translation"}}
                ],
                "samplers": [
                    {"input": sway_time_acc, "output": sway_trans_acc, "interpolation": "LINEAR"}
                ],
            },
        ],
    }
    return b.finish(gltf)


def make_many_bones(joint_count=1100):
    b = Builder()
    positions = [(-1.0, -1.0, 0.0), (1.0, -1.0, 0.0), (-1.0, 1.0, 0.0), (1.0, 1.0, 0.0)]
    normals = [(0.0, 0.0, 1.0)] * 4
    joints0 = [(0, 1, 2, 3)] * 4
    joints1 = [(4, 5, 6, joint_count - 1)] * 4
    weights0 = [(0.05, 0.05, 0.05, 0.05)] * 4
    weights1 = [(0.05, 0.05, 0.05, 0.65)] * 4
    indices = [0, 1, 2, 2, 1, 3]

    pos_acc = add_vec3_accessor(b, positions, bounds=True)
    normal_acc = add_vec3_accessor(b, normals)
    joints0_acc = add_vec4_ushort_accessor(b, joints0)
    joints1_acc = add_vec4_ushort_accessor(b, joints1)
    weights0_acc = add_vec4_float_accessor(b, weights0)
    weights1_acc = add_vec4_float_accessor(b, weights1)
    index_acc = add_indices(b, indices)
    ibm_acc = add_mat4_accessor(
        b,
        [[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]] * joint_count,
    )

    times = [0.0, 1.0, 2.0, 3.0, 4.0]
    quats = [
        (0.0, 0.0, 0.0, 1.0),
        (0.0, 0.0, math.sin(math.pi / 4), math.cos(math.pi / 4)),
        (0.0, 0.0, 1.0, 0.0),
        (0.0, 0.0, -math.sin(math.pi / 4), math.cos(math.pi / 4)),
        (0.0, 0.0, 0.0, 1.0),
    ]
    time_acc = add_scalar_accessor(b, times)
    rot_acc = add_rotation_accessor(b, quats)

    nodes = [{"name": "SkinnedMesh", "mesh": 0, "skin": 0}]
    for joint in range(joint_count):
        nodes.append({"name": "Joint_%04d" % joint})

    gltf = {
        "asset": {"version": "2.0", "generator": "generate_animation_test_models.py"},
        "scene": 0,
        "scenes": [{"nodes": list(range(len(nodes)))}],
        "nodes": nodes,
        "skins": [
            {
                "name": "ManyBonesSkin",
                "joints": list(range(1, joint_count + 1)),
                "inverseBindMatrices": ibm_acc,
            }
        ],
        "meshes": [
            {
                "name": "Quad",
                "primitives": [
                    {
                        "attributes": {
                            "POSITION": pos_acc,
                            "NORMAL": normal_acc,
                            "JOINTS_0": joints0_acc,
                            "JOINTS_1": joints1_acc,
                            "WEIGHTS_0": weights0_acc,
                            "WEIGHTS_1": weights1_acc,
                        },
                        "indices": index_acc,
                        "material": 0,
                        "mode": 4,
                    }
                ],
            }
        ],
        "materials": [material()],
        "animations": [
            {
                "name": "Twist",
                "channels": [
                    {
                        "sampler": 0,
                        "target": {"node": joint_count, "path": "rotation"},
                    }
                ],
                "samplers": [
                    {"input": time_acc, "output": rot_acc, "interpolation": "LINEAR"}
                ],
            }
        ],
    }
    return b.finish(gltf)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    output = os.path.join(root, "assets", "models", "tests")
    os.makedirs(output, exist_ok=True)

    for name, document in (
        ("bend.gltf", make_bend()),
        ("bend_blend.gltf", make_bend(blend=True)),
        ("many_bones.gltf", make_many_bones()),
    ):
        path = os.path.join(output, name)
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(document, handle, indent=1)
            handle.write("\n")
        print("wrote", path)


if __name__ == "__main__":
    main()
