"""Integration coverage for the committed quadratic elbow mesh."""
from __future__ import annotations

import csv
import json
import math
import os
import tempfile
import unittest
from pathlib import Path
import sys

MODULE = Path(__file__).resolve().parents[2] / 'src' / 'OperatorsModel'
sys.path.insert(0, str(MODULE))
from calculix_mesh import read_mesh
from calculix_solver import CalculiXAdapter
from parameter_settings import ParameterSettings

ROOT = Path(__file__).resolve().parents[2]
MSH = ROOT / 'models' / 'pipe_bend_D100_t5_90deg_h20.msh'
BASE_CONFIG = Path(__file__).with_name('dn500_closed_end.json')
SURFACE_ENTITIES = {'inner_wall': (4, 6, 8), 'left_end': (2,), 'right_end': (7,)}
TET_FACES = ((0, 1, 2, 4, 5, 6), (0, 1, 3, 4, 8, 7),
             (1, 2, 3, 5, 9, 8), (0, 2, 3, 6, 7, 9))
TET_EDGES = ((0, 1), (1, 2), (2, 0), (0, 3), (1, 3), (2, 3))


def msh_to_calculix_fragment(source: Path, target: Path) -> dict[str, int]:
    """Convert the committed Gmsh MSH2 C3D10 elbow to a self-contained INP.

    Gmsh's quadratic edge order is normalized by nearest geometric edge
    midpoint, matching PVGeometry's exportModelInp convention. Surface faces
    are matched by their three corner nodes and then emitted using C3D10 S1-S4.
    """
    lines = source.read_text(encoding='ascii').splitlines()
    node_start = lines.index('$Nodes')
    node_count = int(lines[node_start + 1])
    nodes: dict[int, tuple[float, float, float]] = {}
    for row in lines[node_start + 2:node_start + 2 + node_count]:
        values = row.split()
        nodes[int(values[0])] = tuple(map(float, values[1:4]))

    element_start = lines.index('$Elements')
    element_count = int(lines[element_start + 1])
    elements: dict[int, list[int]] = {}
    surface_triangles: dict[int, list[list[int]]] = {}
    for row in lines[element_start + 2:element_start + 2 + element_count]:
        values = list(map(int, row.split()))
        kind, tag_count = values[1], values[2]
        entity = values[4] if tag_count > 1 else values[3]
        connectivity = values[3 + tag_count:]
        if kind == 11:
            gmsh_nodes = connectivity
            corners, raw_mids = gmsh_nodes[:4], gmsh_nodes[4:]
            unused = set(raw_mids)
            ordered = list(corners)
            for first, second in TET_EDGES:
                midpoint = tuple((nodes[corners[first]][axis] + nodes[corners[second]][axis]) / 2
                                 for axis in range(3))
                node = min(unused, key=lambda item: sum(
                    (nodes[item][axis] - midpoint[axis]) ** 2 for axis in range(3)))
                ordered.append(node)
                unused.remove(node)
            elements[len(elements) + 1] = ordered
        elif kind == 9:
            surface_triangles.setdefault(entity, []).append(connectivity)

    face_candidates: dict[tuple[int, int, int], list[tuple[int, int]]] = {}
    for element_id, connectivity in elements.items():
        for face_number, positions in enumerate(TET_FACES, 1):
            corners = tuple(sorted(connectivity[index] for index in positions[:3]))
            face_candidates.setdefault(corners, []).append((element_id, face_number))
    face_lookup = {corners: rows[0] for corners, rows in face_candidates.items() if len(rows) == 1}

    surfaces: dict[str, list[tuple[int, int]]] = {}
    surface_nodes: dict[str, set[int]] = {}
    for name, entities in SURFACE_ENTITIES.items():
        rows = []
        nset = set()
        for entity in entities:
            for triangle in surface_triangles[entity]:
                face = face_lookup.get(tuple(sorted(triangle[:3])))
                if face is None:
                    raise ValueError(f'Unmatched MSH surface triangle on entity {entity}')
                rows.append(face)
                element_id, face_number = face
                nset.update(elements[element_id][index] for index in TET_FACES[face_number - 1])
        surfaces[name] = rows
        surface_nodes[name] = nset

    out = ['*NODE']
    out.extend(f'{node}, {xyz[0]:.14g}, {xyz[1]:.14g}, {xyz[2]:.14g}'
               for node, xyz in nodes.items())
    out.extend(['*ELEMENT, TYPE=C3D10, ELSET=ALL_ELEMENTS'])
    out.extend(', '.join(map(str, [element, *connectivity]))
               for element, connectivity in elements.items())
    for name, faces in surfaces.items():
        out.append(f'*SURFACE, TYPE=ELEMENT, NAME={name}')
        out.extend(f'{element}, S{face}' for element, face in faces)
        out.append(f'*NSET, NSET={name}')
        node_ids = sorted(surface_nodes[name])
        out.extend(', '.join(map(str, node_ids[index:index + 16]))
                   for index in range(0, len(node_ids), 16))
    target.write_text('\n'.join(out) + '\n', encoding='ascii')
    return {'nodes': len(nodes), 'elements': len(elements),
            **{f'{name}_faces': len(rows) for name, rows in surfaces.items()}}


class C3D10ElbowTests(unittest.TestCase):
    def test_C3D10_mesh_fragment_contract(self):
        with tempfile.TemporaryDirectory(prefix='c3d10_mesh_') as directory:
            target = Path(directory) / 'elbow.inp'
            counts = msh_to_calculix_fragment(MSH, target)
            mesh = read_mesh(target)
        self.assertEqual(counts['nodes'], 6609)
        self.assertEqual(counts['elements'], 3273)
        self.assertEqual(counts['inner_wall_faces'], 1064)
        self.assertEqual(counts['left_end_faces'], 31)
        self.assertEqual(counts['right_end_faces'], 31)
        self.assertEqual(set(kind for kind, _ in mesh.elements.values()), {'C3D10'})
        self.assertEqual(len(mesh.surfaces['INNER_WALL']), 1064)

    @unittest.skipUnless(os.environ.get('CCX_EXECUTABLE'),
                         'Set CCX_EXECUTABLE to run real CalculiX integration tests')
    def test_REAL07_C3D10_elbow_mesh_completes(self):
        with tempfile.TemporaryDirectory(prefix='c3d10_solver_') as directory:
            root = Path(directory)
            fragment = root / 'elbow.inp'
            counts = msh_to_calculix_fragment(MSH, fragment)
            config = json.loads(BASE_CONFIG.read_text(encoding='utf-8'))
            config['project']['project_id'] = 'ELBOW-C3D10-001'
            config['project']['project_name'] = 'C3D10 弯头求解回归'
            config['model'].update(model_file=str(fragment), model_type='elbow',
                                   outer_diameter_mm=100., wall_thickness_mm=5.,
                                   length_mm=535.619, pressure_face_set='inner_wall',
                                   left_end_set='left_end', right_end_set='right_end')
            config['validation']['enable_thin_wall_theory_check'] = False
            case = config['load_cases'][0]
            case.update(internal_pressure_MPa=.05,
                        pressure_faces=['inner_wall', 'left_end', 'right_end'],
                        pressure_end_faces=['left_end', 'right_end'],
                        pressure_end_sections={
                            name: {'condition': 'closed', 'inner_diameter_mm': 90.,
                                   'outer_diameter_mm': 100.}
                            for name in ('left_end', 'right_end')},
                        boundary_mode='configured',
                        boundary_conditions=[{
                            'bc_id': 'FIX-INLET', 'type': 'displacement',
                            'target_set': 'left_end', 'ux_mm': 0., 'uy_mm': 0., 'uz_mm': 0.
                        }])
            config_path = root / 'elbow.json'
            config_path.write_text(json.dumps(config), encoding='utf-8')
            settings = ParameterSettings.from_file(config_path)
            result = CalculiXAdapter(
                settings, work_directory=root / 'run',
                executable=os.environ['CCX_EXECUTABLE'], timeout_seconds=600
            ).run('elbow_c3d10')
            self.assertEqual(counts['elements'], 3273)
            self.assertEqual(result.time, 1.)
            self.assertTrue(math.isfinite(result.max_displacement_mm))
            self.assertTrue(math.isfinite(result.max_von_mises_stress_MPa))
            self.assertGreater(result.max_displacement_mm, 0.)
            self.assertGreater(result.max_von_mises_stress_MPa, 0.)
            self.assertFalse(result.hoop_stress_applicable)
            with Path(result.nodal_file).open(encoding='utf-8-sig', newline='') as stream:
                row = next(csv.DictReader(stream))
            self.assertEqual(row['sigma_theta_status'], 'not_applicable')
            self.assertEqual(row['sigma_theta_MPa'], '0.0')
            log = Path(result.work_directory, 'ccx.log').read_text(encoding='utf-8')
            self.assertIn('Job finished', log)
            self.assertNotIn('nonpositive jacobian', log.lower())


if __name__ == '__main__':
    unittest.main()
