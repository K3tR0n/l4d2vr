#!/usr/bin/env python3
"""Oyunun kendi karakter kollarini (v_arms_*) modun okudugu .vrhand dosyalarina cevirir.

Kullanim: python bake_arms.py <Left 4 Dead 2 klasoru>
Gerekenler: numpy, pillow. VR/hands icindeki left.vrhand ve right.vrhand (bake_hands.py) hazir olmali.

Dosyalar oyunun kendi modellerinden senin bilgisayarinda uretilir, dagitilmamali. Eller SteamVR
iskeletinin durusuna oturtulur, boylece parmaklar eldivenlerle ayni sekilde hareket eder. Kol
icin fazladan eklemler vardir: arm_lower_0 (bilek) .. arm_lower_3 (dirsek) ve arm_upper.
Dosya duzeni bake_hands.py ile ayni.
"""
import io, os, re, struct, sys
import numpy as np
from PIL import Image

TEXTURE_SIZE = 1024
LOWER = 4
SURVIVORS = ('mechanic_new', 'gambler_new', 'coach_new', 'producer_new', 'bill', 'francis', 'louis', 'zoey')


class Pak:
    def __init__(self, game):
        self.files = {}
        for folder in ('left4dead2', 'left4dead2_dlc1', 'left4dead2_dlc2', 'left4dead2_dlc3', 'update'):
            base = os.path.join(game, folder)
            path = os.path.join(base, 'pak01_dir.vpk')
            if not os.path.exists(path):
                continue
            data = open(path, 'rb').read()
            version, tree = struct.unpack_from('<2I', data, 4)
            at = start = 12 if version == 1 else 28

            def text():
                nonlocal at
                end = data.index(b'\0', at)
                value, at = data[at:end].decode('latin1'), end + 1
                return value
            while ext := text():
                while directory := text():
                    while name := text():
                        _, preload, archive, offset, length, _ = struct.unpack_from('<IHHIIH', data, at)
                        at += 18
                        self.files[f'{directory}/{name}.{ext}'.lower()] = (
                            data[at:at + preload], base, archive, offset + (start + tree if archive == 0x7fff else 0), length)
                        at += preload

    def __contains__(self, name):
        return name.lower() in self.files

    def read(self, name):
        head, base, archive, offset, length = self.files[name.lower()]
        if not length:
            return head
        with open(os.path.join(base, 'pak01_dir.vpk' if archive == 0x7fff else f'pak01_{archive:03d}.vpk'), 'rb') as f:
            f.seek(offset)
            return head + f.read(length)


def string(data, at):
    return data[at:data.index(b'\0', at)].decode('latin1')


def read_texture(data):
    width, height = struct.unpack_from('<2H', data, 16)
    fmt = struct.unpack_from('<i', data, 52)[0]
    if fmt in (13, 14, 15):
        size = max(1, width // 4) * max(1, height // 4) * (8 if fmt == 13 else 16)
        header = (b'DDS ' + struct.pack('<7I', 124, 0x81007, height, width, size, 0, 0) + b'\0' * 44
                  + struct.pack('<2I4s5I', 32, 4, {13: b'DXT1', 14: b'DXT3', 15: b'DXT5'}[fmt], 0, 0, 0, 0, 0)
                  + struct.pack('<5I', 0x1000, 0, 0, 0, 0))
        return Image.open(io.BytesIO(header + data[-size:])).convert('RGB')
    channels = {0: 4, 2: 3, 3: 3, 12: 4}[fmt]
    pixels = np.frombuffer(data[-width * height * channels:], 'u1').reshape(height, width, channels)
    return Image.fromarray((pixels[:, :, [2, 1, 0]] if fmt in (3, 12) else pixels[:, :, :3]).copy())


def read_model(pak, name):
    mdl, vvd, vtx = (pak.read(name + ext) for ext in ('.mdl', '.vvd', '.dx90.vtx'))
    count, at = struct.unpack_from('<2i', mdl, 156)
    bones = {}
    names = []
    for i in range(count):
        o = at + 216 * i
        names.append(string(mdl, o + struct.unpack_from('<i', mdl, o)[0]).replace('ValveBiped.', ''))
        matrix = np.eye(4)
        matrix[:3] = np.frombuffer(mdl, '<f4', 12, o + 96).reshape(3, 4)
        bones[names[-1]] = np.linalg.inv(matrix)

    fixups, fixup_at, vertex_at, tangent_at = struct.unpack_from('<4i', vvd, 48)
    dtype = np.dtype([('w', '<f4', 3), ('b', 'u1', 3), ('n', 'u1'), ('p', '<f4', 3), ('no', '<f4', 3), ('uv', '<f4', 2)])
    vertices = np.frombuffer(vvd, dtype, (tangent_at - vertex_at) // 48, vertex_at)
    if fixups:
        parts = [struct.unpack_from('<3i', vvd, fixup_at + 12 * i) for i in range(fixups)]
        vertices = np.concatenate([vertices[start:start + size] for _, start, size in parts])

    def triangles(group_size):
        result = []
        parts, part_at = struct.unpack_from('<2i', vtx, 28)
        for part in range(parts):
            t, m = part_at + 8 * part, struct.unpack_from('<i', mdl, 236)[0] + 16 * part
            models, offset = struct.unpack_from('<2i', vtx, t)
            models_at = m + struct.unpack_from('<i', mdl, m + 12)[0]
            for model in range(models):
                lods, lod_offset = struct.unpack_from('<2i', vtx, t + offset + 8 * model)
                if not lods:
                    continue
                lod = t + offset + 8 * model + lod_offset
                meshes, mesh_offset = struct.unpack_from('<2i', vtx, lod)
                o = models_at + 148 * model
                mesh_at, _, first = struct.unpack_from('<3i', mdl, o + 76)
                for mesh in range(meshes):
                    e = lod + mesh_offset + 9 * mesh
                    groups, group_offset = struct.unpack_from('<2i', vtx, e)
                    base = first // 48 + struct.unpack_from('<i', mdl, o + mesh_at + 116 * mesh + 12)[0]
                    for group in range(groups):
                        g = e + group_offset + group_size * group
                        n, vertex_offset, indices, index_offset = struct.unpack_from('<4i', vtx, g)
                        assert 0 < n < 70000 and 0 <= indices < 400000 and indices % 3 == 0
                        original = np.array([struct.unpack_from('<H', vtx, g + vertex_offset + 9 * i + 4)[0] for i in range(n)])
                        result.append(base + original[np.frombuffer(vtx, '<u2', indices, g + index_offset)])
        result = np.concatenate(result).reshape(-1, 3)
        assert result.max() < len(vertices)
        return result
    try:
        indices = triangles(33)
    except (AssertionError, struct.error, ValueError, IndexError):
        indices = triangles(25)

    texture_at = struct.unpack_from('<i', mdl, 208)[0]
    material = string(mdl, texture_at + struct.unpack_from('<i', mdl, texture_at)[0])
    folders, folder_at = struct.unpack_from('<2i', mdl, 212)
    for i in range(folders):
        folder = string(mdl, struct.unpack_from('<i', mdl, folder_at + 4 * i)[0])
        path = f'materials/{folder}{material}.vmt'.replace('\\', '/').replace('//', '/')
        if path in pak:
            break
    base = re.search(r'\$basetexture"?\s+"?([^"\s]+)', pak.read(path).decode('latin1'), re.I).group(1).replace('\\', '/')
    return names, bones, vertices, indices, read_texture(pak.read(f'materials/{base}.vtf'))


def read_glove(path):
    data = open(path, 'rb').read()
    count = struct.unpack_from('<4s4I', data)[3]
    joints = {}
    for i in range(count):
        o = 20 + 80 * i
        matrix = np.eye(4)
        matrix[:3] = np.frombuffer(data, '<f4', 12, o + 32).reshape(3, 4)
        joints[data[o:o + 32].split(b'\0')[0].decode()] = matrix
    return joints


def unit(v):
    return v / np.linalg.norm(v)


def frame(origin, z, x):
    """Sutunlar: x, y, z, yer. HandArmFrame (vr_hands_mesh.cpp) ile ayni."""
    z = unit(z)
    x = unit(x - z * (x @ z))
    matrix = np.eye(4)
    matrix[:3, 0], matrix[:3, 1], matrix[:3, 2], matrix[:3, 3] = x, np.cross(z, x), z, origin
    return matrix


def rotation_between(a, b):
    a, b = unit(a), unit(b)
    v, c = np.cross(a, b), a @ b
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k / (1 + c)


def bake(pak, survivor, side, glove, target):
    names, bones, vertices, indices, image = read_model(pak, f'models/weapons/arms/v_arms_{survivor}')
    s, S = side[0], side[0].upper()
    source = lambda bone: bones[f'Bip01_{S}_{bone}'][:3, 3]
    inverse = {name: matrix for name, matrix in glove.items()}
    joint = {name: np.linalg.inv(matrix)[:3, 3] for name, matrix in glove.items()}
    wrist_name = f'wrist_{s}'
    finger_names = {'1': 'index', '2': 'middle', '3': 'ring', '4': 'pinky'}

    # Elin tamami: yon ve boy bilekten orta parmaga ve isaretten serceye olculur
    def hand_axes(wrist, index, middle, pinky):
        z = unit(middle - wrist)
        x = index - pinky
        x = unit(x - z * (x @ z))
        return np.stack([x, np.cross(z, x), z], 1)
    sw, si, sm, sp = source('Hand'), source('Finger1'), source('Finger2'), source('Finger4')
    tw, ti, tm, tp = joint[wrist_name], joint[f'finger_index_0_{s}'], joint[f'finger_middle_0_{s}'], joint[f'finger_pinky_0_{s}']
    rotation = hand_axes(tw, ti, tm, tp) @ hand_axes(sw, si, sm, sp).T
    scale = 0.5 * (np.linalg.norm(tm - tw) / np.linalg.norm(sm - sw) + np.linalg.norm(ti - tp) / np.linalg.norm(si - sp))
    hand = lambda p: tw + (p - sw) @ rotation.T * scale

    # Parmaklar: her kemik kendi yonune cevrilir ve boyuna uzatilir
    maps, joints_of = {}, {}
    chains = {'0': [f'finger_thumb_{i}_{s}' for i in range(3)] + [f'finger_thumb_{s}_end']}
    for digit, name in finger_names.items():
        chains[digit] = [f'finger_{name}_{i}_{s}' for i in range(3)] + [f'finger_{name}_{s}_end']
    for digit, chain in chains.items():
        own = [f'Finger{digit}', f'Finger{digit}1', f'Finger{digit}2']
        heads = [source(b) for b in own]
        used = np.array([names[b] == f'Bip01_{S}_{own[2]}' for b in vertices['b'][:, 0]]) & (vertices['w'][:, 0] > 0.6)
        direction = unit(heads[2] - heads[1])
        tip = vertices['p'][used]
        # Kemik parmagin ucuna kadar uzanir
        heads.append(heads[2] + unit(tip.mean(0) - heads[2]) * ((tip - heads[2]) @ direction).max())
        ends = [joint[c] if c in joint else None for c in chain]
        if ends[3] is None:
            ends[3] = ends[2] + unit(ends[2] - ends[1]) * np.linalg.norm(heads[3] - heads[2]) * scale
        for i, bone in enumerate(own):
            a, b = heads[i + 1] - heads[i], ends[i + 1] - ends[i]
            turned = rotation_between(rotation @ a, b) @ rotation
            along, length = unit(b), np.linalg.norm(b) / np.linalg.norm(a)
            stretch = np.eye(3) * scale + np.outer(along, along) * (length - scale)
            maps[f'Bip01_{S}_{bone}'] = (heads[i], ends[i], stretch @ turned, turned)
            joints_of[f'Bip01_{S}_{bone}'] = chain[i]

    # Avuc, parmak koklerinin yeni yerlerine dogru yumusakca cekilir
    controls = [(hand(source(b)), joint[c]) for b, c in
                [('Finger0', f'finger_thumb_0_{s}')] + [(f'Finger{d}', f'finger_{n}_0_{s}') for d, n in finger_names.items()]]
    controls += [(hand(sw), tw), (hand(source('Forearm') * 0.25 + sw * 0.75), hand(source('Forearm') * 0.25 + sw * 0.75))]

    def palm(p):
        base = hand(p)
        weights = np.stack([1.0 / (np.sum((base - c) ** 2, 1) + 1e-6) ** 1.5 for c, _ in controls], 1)
        weights /= weights.sum(1, keepdims=True)
        return base + weights @ np.array([t - c for c, t in controls])

    elbow, shoulder = hand(source('Forearm')), hand(source('UpperArm'))
    hinge = np.cross(elbow - tw, shoulder - elbow)
    bend = np.linalg.norm(hinge) / np.linalg.norm(elbow - tw) / np.linalg.norm(shoulder - elbow)
    hinge = unit(hinge)
    lateral = ti - tp

    order = [n for n in inverse if n != 'Root'] + [f'arm_lower_{i}' for i in range(LOWER)] + ['arm_upper']
    # Bilekteki on kol el ile doner, dirsekteki dirsegin ekseniyle
    start, end = frame(tw, elbow - tw, lateral), frame(tw, elbow - tw, hinge)
    twist = np.arctan2(end[:3, 0] @ start[:3, 1], end[:3, 0] @ start[:3, 0])
    for i in range(LOWER):
        inverse[f'arm_lower_{i}'] = np.linalg.inv(start)
    inverse['arm_upper'] = np.linalg.inv(frame(elbow, shoulder - elbow, hinge))

    mine = np.array([f'_{S}_' in names[b] for b in vertices['b'][:, 0]])
    faces = indices[mine[indices].all(1)]
    keep, faces = np.unique(faces, return_inverse=True)
    faces = faces.reshape(-1, 3)
    v = vertices[keep]
    position, normal, total = np.zeros((len(v), 3)), np.zeros((len(v), 3)), np.zeros((len(v), len(order)))
    rigid, bent = hand(v['p']), palm(v['p'])
    along = (rigid - tw) @ unit(elbow - tw) / np.linalg.norm(elbow - tw)
    for k in range(3):
        for bone in np.unique(v['b'][:, k]):
            at = np.flatnonzero((v['b'][:, k] == bone) & (v['w'][:, k] > 0) & (v['n'] > k))
            if not len(at):
                continue
            w, name = v['w'][at, k], names[bone]
            if name in maps:
                head, to, matrix, turned = maps[name]
                moved = to + (v['p'][at] - head) @ matrix.T
                total[at, order.index(joints_of[name])] += w
            elif 'UpperArm' in name or 'Clavicle' in name:
                moved, turned = rigid[at], rotation
                total[at, order.index('arm_upper')] += w
            elif 'Forearm' in name or 'ulna' in name:
                moved, turned = rigid[at], rotation
                where = np.clip(along[at], 0, 1) * (LOWER - 1)
                low = np.minimum(where.astype(int), LOWER - 2)
                first = order.index('arm_lower_0')
                np.add.at(total, (at, first + low), w * (1 - (where - low)))
                np.add.at(total, (at, first + low + 1), w * (where - low))
            else:
                moved, turned = bent[at], rotation
                total[at, order.index(wrist_name)] += w
            position[at] += moved * w[:, None]
            normal[at] += v['no'][at] @ turned.T * w[:, None]
    weight = v['w'] * (np.arange(3) < v['n'][:, None])
    position /= weight.sum(1, keepdims=True)
    normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-6)

    out = np.zeros(len(v), dtype=[('p', '<f4', 3), ('n', '<f4', 3), ('uv', '<f4', 2), ('w', '<f4', 4), ('j', 'u1', 4)])
    top = np.argsort(-total, axis=1)[:, :4]
    weights = np.take_along_axis(total, top, 1)
    out['p'], out['n'], out['j'], out['w'] = position, normal, top, weights / weights.sum(1, keepdims=True)

    # Dokunun sadece kolu gosteren parcasi
    uv = v['uv']
    size = image.size[0]
    low = np.floor(uv.min(0) * size - 4).clip(0, size)
    high = np.ceil(uv.max(0) * size + 4).clip(0, size)
    low, high = low.astype(int), high.astype(int)
    out['uv'] = (uv * size - low) / (high - low)
    texture = image.crop((*low, *high)).resize((TEXTURE_SIZE, TEXTURE_SIZE), Image.LANCZOS)
    pixels = np.full((TEXTURE_SIZE, TEXTURE_SIZE, 4), 255, 'u1')
    pixels[:, :, :3] = np.asarray(texture)[:, :, ::-1]

    with open(target, 'wb') as f:
        f.write(struct.pack('<4sIIII', b'VRH1', len(out), faces.size, len(order), TEXTURE_SIZE))
        for name in order:
            f.write(struct.pack('<32s', name.encode()) + inverse[name][:3].astype('<f4').tobytes())
        f.write(out.tobytes() + faces.astype('<u2').tobytes() + pixels.tobytes())
    print(f'{os.path.basename(target)}: {len(out)} kose, {len(faces)} ucgen, olcek {scale:.5f}, on kol {np.linalg.norm(elbow - tw):.3f} m, '
          f'ust kol {np.linalg.norm(shoulder - elbow):.3f} m, dirsek {bend:.2f}, burulma {np.degrees(twist):.0f}')


if __name__ == '__main__':
    game = sys.argv[1]
    folder = os.path.join(game, 'VR', 'hands')
    pak = Pak(game)
    gloves = {side: read_glove(os.path.join(folder, f'{side}.vrhand')) for side in ('left', 'right')}
    for survivor in SURVIVORS:
        for side in ('left', 'right'):
            bake(pak, survivor, side, gloves[side], os.path.join(folder, f'arms_{survivor}_{side}.vrhand'))
