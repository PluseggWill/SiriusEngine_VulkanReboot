"""Restore material properties dropped by FBX2glTF, using the local ORCA FBX.

Reads only binary FBX Material/Properties70 nodes; never executes asset scripts.
Can patch either converted glTF or an imported scene (including prefixed ids).
"""
import argparse
import json
import re
import struct
from pathlib import Path


def materials(path):
    with path.open('rb') as stream:
        if stream.read(23) != b'Kaydara FBX Binary  \x00\x1a\x00':
            raise ValueError('Expected binary FBX')
        version, = struct.unpack('<I', stream.read(4))
        header = '<QQQB' if version >= 7500 else '<IIIB'
        size = struct.calcsize(header)

        def node():
            end, count, length, name_length = struct.unpack(header, stream.read(size))
            if not end:
                return None
            name = stream.read(name_length).decode()
            values = []
            for _ in range(count):
                kind = stream.read(1).decode()
                formats = dict(Y='h', C='?', I='i', F='f', D='d', L='q')
                if kind in formats:
                    fmt = '<' + formats[kind]
                    values.append(struct.unpack(fmt, stream.read(struct.calcsize(fmt)))[0])
                elif kind in ('S', 'R'):
                    count_bytes, = struct.unpack('<I', stream.read(4))
                    value = stream.read(count_bytes)
                    values.append(value.decode() if kind == 'S' else None)
                elif kind in ('f', 'd', 'l', 'i', 'b', 'c'):
                    _, _, count_bytes = struct.unpack('<III', stream.read(12))
                    stream.seek(count_bytes, 1)
                    values.append(None)
                else:
                    raise ValueError(f'Unknown FBX property type {kind}')
            if end > path.stat().st_size or stream.tell() > end:
                raise ValueError('Invalid FBX node bounds')
            return name, values, end

        result = {}
        while (root := node()):
            if root[0] == 'Objects':
                while stream.tell() < root[2] - size:
                    obj = node()
                    if not obj:
                        break
                    if obj[0] == 'Material':
                        properties = {}
                        while stream.tell() < obj[2] - size:
                            child = node()
                            if not child:
                                break
                            if child[0] == 'Properties70':
                                while stream.tell() < child[2] - size:
                                    prop = node()
                                    if not prop:
                                        break
                                    properties[prop[1][0]] = prop[1][4:]
                                    stream.seek(prop[2])
                            stream.seek(child[2])
                        result[obj[1][1].split('\x00')[0]] = properties
                    stream.seek(obj[2])
            stream.seek(root[2])
        return result


def safe_id(name):
    return re.sub('[^a-z0-9]', '_', name.lower()).strip('_')


def restore(source, target, prefix):
    source_materials = materials(source)
    document = json.loads(target.read_text(encoding='utf-8-sig'))
    is_scene = 'entities' in document
    by_id = {prefix + 'mat_' + safe_id(name): (name, props) for name, props in source_materials.items()}
    changed = []
    for material in document['materials']:
        if is_scene:
            name, props = by_id[material['id']]
        else:
            name = material['name']
            props = source_materials[name]
        opacity = props.get('Opacity', [1.0])[0]
        emission = props.get('EmissiveColor', props.get('Emissive', [0.0, 0.0, 0.0]))
        emission_scale = props.get('EmissiveFactor', [1.0])[0]
        emission = [channel * emission_scale for channel in emission]
        if len(emission) != 3:
            raise ValueError(f'Expected RGB emissive color: {name}')
        material['emissiveFactor'] = emission
        double_sided = 'doublesided' in name.lower()
        material['doubleSided'] = double_sided or material.get('doubleSided', False)
        if opacity < 1.0:
            if is_scene:
                material.update(alpha=opacity, alphaMode='blend', transparent=True)
                material['baseColor'][3] = 1.0
            else:
                material['alphaMode'] = 'BLEND'
                material['pbrMetallicRoughness']['baseColorFactor'][3] = opacity
            changed.append({'name': name, 'opacity': opacity})
    if is_scene:
        by_id = {m['id']: m for m in document['materials']}
        for entity in document['entities']:
            if by_id[entity['material']].get('transparent', False):
                entity['renderFlags'] = 'transparent'
    target.write_text(json.dumps(document, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'target': str(target), 'matched': len(document['materials']), 'restored_opacity': changed}))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fbx', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--prefix', default='')
    args = parser.parse_args()
    restore(args.fbx, args.target, args.prefix)
