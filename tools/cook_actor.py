"""Cook skinned body parts exported to .glb into one of the lab's actor files.

Usage: python -I cook_actor.py <output stem> <part.glb>[=skin|absorbent|hard] ... [<skeleton.glb>=skeleton]

Each .glb comes from the NIF tool's glTF export of a body, head, hands or outfit
NIF; what follows `=` is what blood does on its shapes (skin when left out). A
part marked `skeleton` is the export of the race's skeleton NIF: its bones are
written by name, for the bones SCISSORS looks up that no shape is skinned to. The
exporter writes the NIF's own frame scaled to metres under a root turned to
Y-up; this script undoes the scale and ignores the root, so everything written
is in game units in the NIF's frame.

Writes <stem>.actor.json and <stem>.actor.bin. Per skinned mesh:
- vertex records in the game's packed layout (half4 position, half2 UV, ubyte4
  normal, ubyte4 tangent, half4 weights, ubyte4 bone indices; 32 bytes), which
  the paint shaders read as they read the game's own buffers;
- 16-bit indices;
- each bone's world transform and skin-to-bone transform, 3 rows of 4 (rotation,
  then translation), row-major;
- the base colour texture as the PNG the exporter embedded.
And `skeleton`: every named bone's world transform in its rest pose.
"""
import argparse
import json
import struct
from pathlib import Path

UNITS_PER_METRE = 64.0 / 0.9144
COMPONENTS = {5120: ('b', 1), 5121: ('B', 1), 5122: ('h', 2), 5123: ('H', 2), 5125: ('I', 4), 5126: ('f', 4)}
WIDTHS = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
# Vertex descriptor of the records written below: stride 32, UV at 8, normal at
# 12, tangent at 16, skin at 20; position, UV, normal, tangent and skin present.
STRIDE = 32
DESC = (STRIDE // 4) | (2 << 8) | (3 << 16) | (4 << 20) | (5 << 28) | (1 << 44) | (1 << 45) | (1 << 47) | (1 << 48) | (1 << 50)


def identity():
    return [[1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0], [0.0, 0.0, 0.0, 1.0]]


def multiply(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def local_matrix(node):
    if 'matrix' in node:
        m = node['matrix']
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    x, y, z, w = node.get('rotation', [0.0, 0.0, 0.0, 1.0])
    sx, sy, sz = node.get('scale', [1.0, 1.0, 1.0])
    tx, ty, tz = node.get('translation', [0.0, 0.0, 0.0])
    return [
        [(1 - 2 * (y * y + z * z)) * sx, (2 * (x * y - z * w)) * sy, (2 * (x * z + y * w)) * sz, tx],
        [(2 * (x * y + z * w)) * sx, (1 - 2 * (x * x + z * z)) * sy, (2 * (y * z - x * w)) * sz, ty],
        [(2 * (x * z - y * w)) * sx, (2 * (y * z + x * w)) * sy, (1 - 2 * (x * x + y * y)) * sz, tz],
        [0.0, 0.0, 0.0, 1.0],
    ]


def rows_in_units(m):
    """A metre-space transform as 12 floats in game units."""
    return [m[0][0], m[0][1], m[0][2], m[0][3] * UNITS_PER_METRE,
            m[1][0], m[1][1], m[1][2], m[1][3] * UNITS_PER_METRE,
            m[2][0], m[2][1], m[2][2], m[2][3] * UNITS_PER_METRE]


def cook(glb, surface, store, shapes, skeleton):
    data = Path(glb).read_bytes()
    magic, version, total = struct.unpack_from('<III', data, 0)
    if magic != 0x46546C67 or version != 2 or total != len(data):
        raise SystemExit('not a complete .glb')
    json_length, json_kind = struct.unpack_from('<II', data, 12)
    document = json.loads(data[20:20 + json_length])
    bin_start = 20 + json_length
    # A skeleton has no geometry, and its .glb then has no binary chunk.
    blob = b''
    if bin_start < len(data):
        bin_length, bin_kind = struct.unpack_from('<II', data, bin_start)
        blob = data[bin_start + 8:bin_start + 8 + bin_length]

    def view_bytes(index):
        view = document['bufferViews'][index]
        start = view.get('byteOffset', 0)
        return blob[start:start + view['byteLength']], view.get('byteStride')

    def read(index):
        accessor = document['accessors'][index]
        code, size = COMPONENTS[accessor['componentType']]
        width = WIDTHS[accessor['type']]
        raw, stride = view_bytes(accessor['bufferView'])
        stride = stride or size * width
        start = accessor.get('byteOffset', 0)
        pack = struct.Struct('<' + code * width)
        return [pack.unpack_from(raw, start + i * stride) for i in range(accessor['count'])]

    nodes = document['nodes']
    root = document['scenes'][0]['nodes'][0]
    # Each node's transform in the root's own frame: the NIF's frame, in metres.
    world = {root: identity()}
    pending = [root]
    while pending:
        parent = pending.pop()
        for child in nodes[parent].get('children', []):
            world[child] = multiply(world[parent], local_matrix(nodes[child]))
            pending.append(child)

    if surface == 'skeleton':
        for index, node in enumerate(nodes):
            if index in world and node.get('name'):
                skeleton.append({'name': node['name'], 'world': rows_in_units(world[index])})
        print(f'skeleton: {len(skeleton)} bones')
        return
    for index, node in enumerate(nodes):
        if 'mesh' not in node or 'skin' not in node:
            continue
        skin = document['skins'][node['skin']]
        inverse = read(skin['inverseBindMatrices'])
        # A body's stored positions lie in its skin's own space (the vanilla
        # bodies hang about 120 units under the origin); each bone's world
        # times its skin-to-bone transform carries them into place.
        bones = []
        for joint, columns in zip(skin['joints'], inverse):
            skin_to_bone = [[columns[c * 4 + r] for c in range(4)] for r in range(4)]
            bones.append({'name': nodes[joint].get('name', ''), 'world': rows_in_units(world[joint]), 'skinToBone': rows_in_units(skin_to_bone)})
        if len(bones) > 256:
            raise SystemExit(f'{node.get("name")}: {len(bones)} bones; a vertex names its bones by byte')
        for primitive in document['meshes'][node['mesh']]['primitives']:
            attributes = primitive['attributes']
            positions = read(attributes['POSITION'])
            count = len(positions)
            normals = read(attributes['NORMAL']) if 'NORMAL' in attributes else [(0.0, 0.0, 1.0)] * count
            tangents = read(attributes['TANGENT']) if 'TANGENT' in attributes else [(1.0, 0.0, 0.0, 1.0)] * count
            uvs = read(attributes['TEXCOORD_0']) if 'TEXCOORD_0' in attributes else [(0.0, 0.0)] * count
            joints = read(attributes['JOINTS_0'])
            weights = read(attributes['WEIGHTS_0'])
            indices = [i[0] for i in read(primitive['indices'])]
            if count > 65535 or max(indices) > 65535:
                raise SystemExit(f'{node.get("name")}: more than 65535 vertices')
            unorm = lambda v: max(0, min(255, int(round((v * 0.5 + 0.5) * 255.0))))
            record = struct.Struct('<4e2e4B4B4e4B')
            vertices = bytearray()
            for p, n, t, uv, j, w in zip(positions, normals, tangents, uvs, joints, weights):
                total_weight = sum(w) or 1.0
                w = [value / total_weight for value in w]
                vertices += record.pack(p[0] * UNITS_PER_METRE, p[1] * UNITS_PER_METRE, p[2] * UNITS_PER_METRE, 0.0, uv[0], uv[1],
                                        unorm(n[0]), unorm(n[1]), unorm(n[2]), 0, unorm(t[0]), unorm(t[1]), unorm(t[2]), unorm(t[3]),
                                        w[0], w[1], w[2], w[3], j[0], j[1], j[2], j[3])
            shape = {
                'name': node.get('name', f'shape{index}'),
                'material': node.get('extras', {}).get('Material Path', ''),
                'surface': surface,
                'desc': f'{DESC:#x}',
                'stride': STRIDE,
                'vertexCount': count,
                'vertices': store(vertices),
                'indexCount': len(indices),
                'indices': store(struct.pack(f'<{len(indices)}H', *indices)),
                'bones': bones,
            }
            material = document['materials'][primitive['material']] if 'material' in primitive else {}
            texture = material.get('pbrMetallicRoughness', {}).get('baseColorTexture')
            if texture is not None:
                image = document['images'][document['textures'][texture['index']]['source']]
                shape['baseColour'] = store(view_bytes(image['bufferView'])[0])
            shapes.append(shape)
            print(f'{shape["name"]}: {count} vertices, {len(indices) // 3} triangles, {len(bones)} bones')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('stem')
    parser.add_argument('parts', nargs='+', metavar='part.glb[=surface]')
    args = parser.parse_args()

    out = bytearray()

    def store(payload):
        while len(out) % 16:
            out.append(0)
        start = len(out)
        out.extend(payload)
        return [start, len(payload)]

    shapes = []
    skeleton = []
    for part in args.parts:
        glb, _, surface = part.partition('=')
        if surface not in ('', 'skin', 'absorbent', 'hard', 'skeleton'):
            raise SystemExit(f'{part}: the surface is skin, absorbent or hard, or the part is the skeleton')
        cook(glb, surface or 'skin', store, shapes, skeleton)
    if not shapes:
        raise SystemExit('no skinned mesh in the .glb')
    # A skeleton whose rest pose is not the pose the shapes are bound in would put its bones off the body.
    rest = {bone['name'].lower(): bone['world'] for bone in skeleton}
    apart = max((abs(bone['world'][i] - rest[bone['name'].lower()][i]) for shape in shapes for bone in shape['bones']
                 if bone['name'].lower() in rest for i in (3, 7, 11)), default=0.0)
    if skeleton:
        print(f'skeleton and shape bones lie at most {apart:.2f} units apart')
    stem = Path(args.stem)
    Path(f'{stem}.actor.bin').write_bytes(out)
    Path(f'{stem}.actor.json').write_text(json.dumps({'kind': 'gore-maker-actor', 'version': 1, 'shapes': shapes, 'skeleton': skeleton}, indent=1), encoding='ascii')
    print(f'wrote {stem}.actor.json and .bin ({len(out)} bytes)')


if __name__ == '__main__':
    main()
