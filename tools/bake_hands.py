#!/usr/bin/env python3
"""SteamVR eldiven modellerini (vr_glove) modun okudugu kucuk .vrhand dosyalarina cevirir.

Kullanim: python bake_hands.py <SteamVR/resources/rendermodels/vr_glove> <cikti klasoru>
Gerekenler: numpy, pillow

Dosya duzeni (little endian):
  char magic[4] = "VRH1"; uint32 vertexCount, indexCount, jointCount, textureSize
  joint[jointCount]:   char name[32]; float inverseBind[12]   (3 satir x 4 sutun)
  vertex[vertexCount]: float pos[3], normal[3], uv[2], weights[4]; uint8 joints[4]
  uint16 index[indexCount]; uint8 bgra[textureSize][textureSize][4]
"""
import io, json, os, struct, sys
import numpy as np
from PIL import Image

TEXTURE_SIZE = 512
TYPES = {5120: 'i1', 5121: 'u1', 5122: '<i2', 5123: '<u2', 5125: '<u4', 5126: '<f4'}
WIDTH = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}


def bake(src, dst):
    data = open(src, 'rb').read()
    magic, version, _ = struct.unpack_from('<4sII', data)
    assert magic == b'glTF' and version == 2, src
    json_len = struct.unpack_from('<I', data, 12)[0]
    doc = json.loads(data[20:20 + json_len])
    blob = memoryview(data)[20 + json_len + 8:]

    def accessor(index):
        a = doc['accessors'][index]
        v = doc['bufferViews'][a['bufferView']]
        dtype, width = np.dtype(TYPES[a['componentType']]), WIDTH[a['type']]
        offset = v.get('byteOffset', 0) + a.get('byteOffset', 0)
        stride = v.get('byteStride', dtype.itemsize * width)
        raw = np.lib.stride_tricks.as_strided(
            np.frombuffer(blob, 'u1', stride * (a['count'] - 1) + dtype.itemsize * width, offset),
            (a['count'], dtype.itemsize * width), (stride, 1))
        return np.ascontiguousarray(raw).view(dtype).reshape(a['count'], width)

    prim = doc['meshes'][0]['primitives'][0]
    attr = prim['attributes']
    skin = doc['skins'][0]
    names = [doc['nodes'][n]['name'] for n in skin['joints']]
    # glTF matrisleri sutun oncelikli
    inverse_bind = accessor(skin['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1)
    count = doc['accessors'][attr['POSITION']]['count']
    joints = accessor(attr['JOINTS_0'])
    weights = accessor(attr['WEIGHTS_0']).astype('<f4')
    weights = weights / np.maximum(weights.sum(1, keepdims=True), 1e-6)
    indices = accessor(prim['indices']).reshape(-1)
    assert len(names) <= 64 and joints.max() < len(names) and indices.max() < count < 65536

    vertices = np.zeros(count, dtype=[('p', '<f4', 3), ('n', '<f4', 3), ('uv', '<f4', 2), ('w', '<f4', 4), ('j', 'u1', 4)])
    vertices['p'], vertices['n'] = accessor(attr['POSITION']), accessor(attr['NORMAL'])
    vertices['uv'], vertices['w'], vertices['j'] = accessor(attr['TEXCOORD_0']), weights, joints

    material = doc['materials'][prim['material']]['pbrMetallicRoughness']
    image = doc['images'][doc['textures'][material['baseColorTexture']['index']]['source']]
    view = doc['bufferViews'][image['bufferView']]
    start = view.get('byteOffset', 0)
    texture = Image.open(io.BytesIO(blob[start:start + view['byteLength']])).convert('RGBA')
    texture = texture.resize((TEXTURE_SIZE, TEXTURE_SIZE), Image.LANCZOS)
    bgra = np.asarray(texture)[:, :, [2, 1, 0, 3]].copy()
    bgra[:, :, 3] = 255

    with open(dst, 'wb') as f:
        f.write(struct.pack('<4sIIII', b'VRH1', count, len(indices), len(names), TEXTURE_SIZE))
        for name, matrix in zip(names, inverse_bind):
            f.write(struct.pack('<32s', name.encode()) + matrix[:3].astype('<f4').tobytes())
        f.write(vertices.tobytes() + indices.astype('<u2').tobytes() + bgra.tobytes())
    print(f'{os.path.basename(dst)}: {count} kose, {len(indices) // 3} ucgen, {len(names)} kemik, {os.path.getsize(dst) / 1e6:.1f} MB')


if __name__ == '__main__':
    source, target = sys.argv[1:3]
    os.makedirs(target, exist_ok=True)
    for side in ('left', 'right'):
        bake(os.path.join(source, f'vr_glove_{side}_model.glb'), os.path.join(target, f'{side}.vrhand'))
