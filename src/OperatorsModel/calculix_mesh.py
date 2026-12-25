"""Read the self-contained model fragment exported by PVModelBuilder."""
from __future__ import annotations
import math
import re
from dataclasses import dataclass, field
from pathlib import Path


class MeshError(ValueError):
    pass


@dataclass
class Mesh:
    nodes: dict[int, tuple[float, float, float]] = field(default_factory=dict)
    elements: dict[int, tuple[str, tuple[int, ...]]] = field(default_factory=dict)
    nsets: dict[str, set[int]] = field(default_factory=dict)
    elsets: dict[str, set[int]] = field(default_factory=dict)
    surfaces: dict[str, list[tuple[int, int]]] = field(default_factory=dict)


def identifier(value: str) -> str:
    if not isinstance(value, str) or not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]{0,79}', value):
        raise MeshError(f'Invalid set identifier {value!r}')
    return value.upper()


def read_mesh(path: Path) -> Mesh:
    mesh = Mesh()
    keyword, options, flags = '', {}, set()
    pending: list[str] = []
    raw_surfaces: dict[str, list[tuple[str, int]]] = {}
    counts = {'C3D8': 8, 'C3D8R': 8, 'C3D4': 4, 'C3D10': 10}
    try:
        for line in path.read_text(encoding='utf-8-sig').splitlines():
            line = line.strip()
            if not line or line.startswith('**'):
                continue
            if line.startswith('*'):
                if pending:
                    raise MeshError('Truncated element record')
                tokens = [s.strip().upper() for s in line[1:].split(',')]
                keyword = tokens[0]
                if keyword not in {'NODE', 'ELEMENT', 'NSET', 'ELSET', 'SURFACE'}:
                    raise MeshError(f'Unsupported fragment keyword *{keyword}')
                options = dict(t.split('=', 1) for t in tokens[1:] if '=' in t)
                flags = {t for t in tokens[1:] if '=' not in t}
                if keyword == 'ELEMENT' and options.get('TYPE') not in counts:
                    raise MeshError('Supported solids are C3D8/C3D8R/C3D4/C3D10')
                if keyword == 'SURFACE' and options.get('TYPE') != 'ELEMENT':
                    raise MeshError('Only element surfaces are supported')
                continue
            values = [v.strip() for v in line.split(',') if v.strip()]
            if keyword == 'NODE':
                node = int(values[0])
                xyz = tuple(float(v) for v in values[1:])
                if node <= 0 or node in mesh.nodes or len(xyz) != 3 or not all(map(math.isfinite, xyz)):
                    raise MeshError('Invalid or duplicate node')
                mesh.nodes[node] = xyz
                if 'NSET' in options:
                    mesh.nsets.setdefault(identifier(options['NSET']), set()).add(node)
            elif keyword == 'ELEMENT':
                pending.extend(values)
                count = counts[options['TYPE']]
                if len(pending) < count + 1:
                    continue
                if len(pending) != count + 1:
                    raise MeshError('Wrong element connectivity length')
                element, *nodes = map(int, pending)
                if element <= 0 or element in mesh.elements or len(set(nodes)) != count:
                    raise MeshError('Invalid, duplicate or degenerate element')
                mesh.elements[element] = options['TYPE'], tuple(nodes)
                if 'ELSET' in options:
                    mesh.elsets.setdefault(identifier(options['ELSET']), set()).add(element)
                pending = []
            elif keyword in {'NSET', 'ELSET'}:
                target = mesh.nsets if keyword == 'NSET' else mesh.elsets
                ids = list(map(int, values))
                if 'GENERATE' in flags:
                    if len(ids) != 3 or ids[2] <= 0 or ids[1] < ids[0]:
                        raise MeshError('Invalid GENERATE set')
                    ids = list(range(ids[0], ids[1] + 1, ids[2]))
                target.setdefault(identifier(options[keyword]), set()).update(ids)
            elif keyword == 'SURFACE':
                if len(values) != 2 or not re.fullmatch('S[1-6]', values[1].upper()):
                    raise MeshError('Invalid element face record')
                raw_surfaces.setdefault(identifier(options['NAME']), []).append((values[0].upper(), int(values[1][1:])))
            else:
                raise MeshError('Data before a supported keyword')
        if pending or not mesh.nodes or not mesh.elements:
            raise MeshError('Empty or incomplete mesh')
        for _, nodes in mesh.elements.values():
            if not set(nodes) <= mesh.nodes.keys():
                raise MeshError('Connectivity references a missing node')
        for name, ids in mesh.nsets.items():
            if not ids or not ids <= mesh.nodes.keys():
                raise MeshError(f'Invalid node set {name}')
        for name, ids in mesh.elsets.items():
            if not ids or not ids <= mesh.elements.keys():
                raise MeshError(f'Invalid element set {name}')
        if mesh.elsets.get('ALL_ELEMENTS') != mesh.elements.keys():
            raise MeshError('ALL_ELEMENTS must contain every element')
        for name, rows in raw_surfaces.items():
            faces = []
            for target, face in rows:
                ids = {int(target)} if target.isdigit() else mesh.elsets.get(target, set())
                if not ids:
                    raise MeshError(f'Unknown surface target {target}')
                for element in sorted(ids):
                    if element not in mesh.elements or face > (6 if mesh.elements[element][0].startswith('C3D8') else 4):
                        raise MeshError('Surface references an invalid element face')
                    faces.append((element, face))
            if len(set(faces)) != len(faces):
                raise MeshError(f'Duplicate faces in {name}')
            mesh.surfaces[name] = faces
        return mesh
    except (ValueError, KeyError, IndexError) as exc:
        if isinstance(exc, MeshError):
            raise
        raise MeshError(f'Malformed mesh fragment {exc}') from exc


# CalculiX C3D8 face numbering, zero-based local node positions.
HEX_FACES = ((0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1),
             (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0))


# Local corners followed by the three edge nodes in CalculiX C3D10 order.
TET_FACES = ((0, 1, 2, 4, 5, 6), (0, 1, 3, 4, 8, 7),
             (1, 2, 3, 5, 9, 8), (0, 2, 3, 6, 7, 9))


def face_center(mesh: Mesh, element: int, face: int) -> tuple[float, float, float]:
    """Evaluate the face geometry at its parametric centre (S1-based)."""
    kind, nodes = mesh.elements[element]
    if kind in ('C3D8', 'C3D8R'):
        positions = HEX_FACES[face - 1]
        weights = (.25,) * 4
    elif kind == 'C3D4':
        positions = TET_FACES[face - 1][:3]
        weights = (1/3,) * 3
    elif kind == 'C3D10':
        positions = TET_FACES[face - 1]
        # Quadratic triangle shape functions at barycentric (1/3, 1/3, 1/3).
        weights = (-1/9,) * 3 + (4/9,) * 3
    else:
        raise MeshError(f'Unsupported pressure element {kind}')
    points = [mesh.nodes[nodes[i]] for i in positions]
    return tuple(sum(w * point[axis] for w, point in zip(weights, points))
                 for axis in range(3))


def closed_end_reference(mesh: Mesh, model: dict) -> tuple[list[str], list[tuple[int, int]]]:
    """Return radial-free supports and annular end faces for the Z-axis benchmark.

    This automatic mode deliberately requires the structured C3D8 straight-pipe
    contract. General models use their explicitly configured supports.
    """
    ri = float(model['outer_diameter_mm']) / 2 - float(model['wall_thickness_mm'])
    ro = float(model['outer_diameter_mm']) / 2
    length = float(model['length_mm'])
    tol = max(length, ro) * 1e-7
    if any(kind != 'C3D8' for kind, _ in mesh.elements.values()):
        raise MeshError('Automatic closed-end reference requires C3D8')
    if any(not ri-tol <= math.hypot(x, y) <= ro+tol or not -tol <= z <= length+tol
           for x, y, z in mesh.nodes.values()):
        raise MeshError('Reference mode requires a straight circular pipe about Z, origin (0,0,0)')
    for key, z in [('left_end_set', 0.), ('right_end_set', length)]:
        expected = {n for n, xyz in mesh.nodes.items() if abs(xyz[2] - z) <= tol}
        if not expected or mesh.nsets.get(identifier(model[key])) != expected:
            raise MeshError('End sets must contain exactly the end-plane nodes')
    left = mesh.nsets[identifier(model['left_end_set'])]
    # Ty and Rz removed by Uy at opposite X-axis points. Tx removed by Ux
    # on the Y axis. All three allow radial displacement at their locations.
    def anchor(x: float, y: float) -> int:
        node = min(left, key=lambda n: math.hypot(mesh.nodes[n][0]-x, mesh.nodes[n][1]-y))
        if math.hypot(mesh.nodes[node][0]-x, mesh.nodes[node][1]-y) > tol:
            raise MeshError('Reference supports need end-plane cardinal nodes')
        return node
    boundary = [f"{model['left_end_set']}, 3, 3, 0.",
                f'{anchor(ri, 0.)}, 2, 2, 0.', f'{anchor(-ri, 0.)}, 2, 2, 0.',
                f'{anchor(0., ri)}, 1, 1, 0.']
    ends = []
    for element, (_, nodes) in mesh.elements.items():
        for face, indices in enumerate(HEX_FACES, 1):
            zs = [mesh.nodes[nodes[i]][2] for i in indices]
            if all(abs(z) <= tol for z in zs) or all(abs(z-length) <= tol for z in zs):
                ends.append((element, face))
    if not ends:
        raise MeshError('No annular end faces')
    radii = [math.hypot(x, y) for x, y, _ in mesh.nodes.values()]
    if abs(min(radii)-ri) > tol or abs(max(radii)-ro) > tol:
        raise MeshError('Configured pipe radii disagree with mesh')
    return boundary, ends
