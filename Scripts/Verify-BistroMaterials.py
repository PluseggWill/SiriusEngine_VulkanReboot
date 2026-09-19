"""Verify locally generated Bistro material contracts against the original FBX/DDS."""
import importlib.util
import argparse
import json
import math
import struct
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--require-batched', action='store_true', help='Also require all three generated batched scenes')
args = parser.parse_args()
spec = importlib.util.spec_from_file_location('restore', Path(__file__).with_name('Restore-BistroMaterials.py'))
restore = importlib.util.module_from_spec(spec)
spec.loader.exec_module(restore)


def unused_occlusion(path):
    data = path.read_bytes()
    height, width = struct.unpack_from('<II', data, 12)
    fourcc = data[84:88]
    assert fourcc in (b'DXT1', b'DXT3', b'DXT5'), (path, fourcc)
    stride = 8 if fourcc == b'DXT1' else 16
    blocks_x = (width + 3) // 4
    blocks_y = (height + 3) // 4
    for block in range(blocks_x * blocks_y):
        offset = 128 + block * stride + (0 if stride == 8 else 8)
        a, b, indices = struct.unpack_from('<HHI', data, offset)
        r0, r1 = (a >> 11) & 31, (b >> 11) & 31
        red = (r0, r1, 2 * r0 + r1, r0 + 2 * r1) if a > b or fourcc != b'DXT1' else (r0, r1, r0 + r1, 0)
        for pixel in range(16):
            x, y = block % blocks_x * 4 + pixel % 4, block // blocks_x * 4 + pixel // 4
            if x < width and y < height and red[(indices >> (pixel * 2)) & 3] != 0:
                return False
    return True


def check(condition, message):
    if not condition:
        raise AssertionError(message)


source = ROOT / 'Data/Models/bistro/source/Bistro_v5_2'
orms = list((source / 'Textures').glob('*_Specular.dds'))
authored_files = {p.name.lower() for p in (source / 'Textures').glob('*.dds')}
check(len(orms) == 201 and all(unused_occlusion(p) for p in orms),
      'Bistro v5.2 unused AO convention changed; review import preset')
counts = {}
for part, prefix, expected_count in (('interior', 'int_', 70), ('exterior', 'ext_', 132)):
    fbx = restore.materials(source / f'Bistro{part.title()}.fbx')
    by_id = {prefix + 'mat_' + restore.safe_id(name): (name, properties) for name, properties in fbx.items()}
    scene = json.loads((ROOT / f'Data/Scenes/bistro_{part}.json').read_text(encoding='utf-8-sig'))
    textures = {t['id']: t for t in scene['textures']}
    check(len(scene['materials']) == expected_count, f'{part}: material count')
    for resource in scene['meshes'] + scene['textures']:
        check((ROOT / resource['path']).is_file(), f'Missing resource: {resource}')
    maps = dict(base=0, normal=0, orm=0, emissive=0, transparent=0)
    for mat in scene['materials']:
        name, props = by_id[mat['id']]
        color = textures[mat['texture']]
        check(color.get('srgb') is True, f'{name}: base color must be sRGB')
        stem = Path(color['path']).name.removeprefix('tex_').split('_basecolor')[0]
        check(mat.get('normalYSign') == -1 and mat.get('normalTwoChannel') is True,
              f'{name}: DirectX BC5 normal convention')
        check(mat.get('occlusionStrength') == 0, f'{name}: unused AO must be neutral')
        for key, suffix, srgb, counter in (
            ('normalTexture', '_Normal.dds', False, 'normal'),
            ('ormTexture', '_Specular.dds', False, 'orm'),
            ('emissiveTexture', '_Emissive.dds', True, 'emissive')):
            authored = (stem + suffix).lower() in authored_files
            check((key in mat) == authored, f'{name}: missing/unexpected {key}')
            if authored:
                check(textures[mat[key]].get('srgb') is srgb, f'{name}: {key} color space')
                maps[counter] += 1
        check(mat['roughness'] == 1 and mat['metallic'] == (1 if 'ormTexture' in mat else 0),
              f'{name}: factors must preserve packed ORM')
        emission = props.get('EmissiveColor', props.get('Emissive', [0, 0, 0]))
        scale = props.get('EmissiveFactor', [1])[0]
        check(all(math.isclose(a, b * scale, abs_tol=1e-6) for a, b in zip(mat['emissiveFactor'], emission)),
              f'{name}: FBX emissive factor')
        opacity = props.get('Opacity', [1])[0]
        diffuse = props.get('DiffuseColor', props.get('Diffuse', [1, 1, 1]))
        check(all(math.isclose(a, b, abs_tol=1e-6) for a, b in zip(mat['baseColor'][:3], diffuse)),
              f'{name}: FBX diffuse factor')
        check(math.isclose(mat['alpha'] * mat['baseColor'][3], opacity, abs_tol=1e-6), f'{name}: opacity')
        if 'doublesided' in name.lower():
            check(mat.get('doubleSided') is True, f'{name}: double sided')
        if opacity < 1:
            check(mat['alphaMode'] == 'blend' and mat['transparent'], f'{name}: glass blending')
            check(all(e['renderFlags'] == 'transparent' for e in scene['entities'] if e['material'] == mat['id']),
                  f'{name}: transparent entity classification')
            maps['transparent'] += 1
        maps['base'] += 1
    counts[part] = dict(materials=expected_count, textures=len(textures), **maps)
combined = json.loads((ROOT / 'Data/Scenes/bistro.json').read_text(encoding='utf-8-sig'))
check(len(combined['materials']) == 202 and len(combined['entities']) == 3653, 'Combined scene completeness')


def indices_per_material(scene):
    meshes = {}
    for mesh in scene['meshes']:
        with (ROOT / mesh['path']).open('rb') as blob:
            magic, version, _, _, indices = struct.unpack('<5I', blob.read(20))
        check(magic == 0x48534D53 and version == 1 and indices % 3 == 0, f'Invalid mesh: {mesh}')
        meshes[mesh['id']] = indices
    logicals = {m['id']: m['lodMeshes'] for m in scene['logicalMeshes']}
    result = Counter()
    for entity in scene['entities']:
        lods = logicals[entity['logicalMesh']]
        check(len(lods) == 1, 'Bistro triangle acceptance requires a single authored LOD')
        result[entity['material']] += meshes[lods[0]]
    return result


batched = {}
for part, name in (('interior', 'bistro_interior'), ('exterior', 'bistro_exterior'), ('combined', 'bistro')):
    path = ROOT / f'Data/Scenes/{name}_batched.json'
    if not path.is_file():
        check(not args.require_batched, f'Missing batched scene: {path}')
        continue
    original = json.loads((ROOT / f'Data/Scenes/{name}.json').read_text(encoding='utf-8-sig'))
    batch = json.loads(path.read_text(encoding='utf-8-sig'))
    for resource in batch['meshes'] + batch['textures']:
        check((ROOT / resource['path']).is_file(), f'Missing batched resource: {resource}')
    check(batch['materials'] == original['materials'] and batch['textures'] == original['textures'],
          f'{part}: batching changed material/texture definitions')
    original_indices = indices_per_material(original)
    check(indices_per_material(batch) == original_indices, f'{part}: batching lost/changed material triangles')
    blend_ids = {m['id'] for m in original['materials'] if m.get('transparent') or m.get('alphaMode') == 'blend'}
    def transparent_entities(scene):
        return Counter(json.dumps(e, sort_keys=True) for e in scene['entities'] if e['material'] in blend_ids)
    check(transparent_entities(batch) == transparent_entities(original), f'{part}: batching changed transparent sorting units')
    batched[part] = dict(original_entities=len(original['entities']), entities=len(batch['entities']),
                         triangles=sum(original_indices.values()) // 3,
                         transparent_entities=sum(transparent_entities(batch).values()))
print(json.dumps(dict(status='passed', source_unused_ao_maps=len(orms), parts=counts, batched=batched), indent=2))
