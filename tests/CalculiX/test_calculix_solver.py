import copy
import csv
import json
import math
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

MODULE = Path(__file__).resolve().parents[2] / 'src' / 'OperatorsModel'
sys.path.insert(0,str(MODULE))
from calculix_solver import (CalculiXAdapter, CalculiXInputError, CalculiXExecutionError,
                             CalculiXResultError, parse_calculix_results, verify_against_thin_wall,
                             build_code_check)
from calculix_mesh import read_mesh, closed_end_reference, HEX_FACES, MeshError
from calculix_results import read_frd, von_mises, principal_stresses
from parameter_settings import ParameterSettings

CONFIG = MODULE/'analysis_config.json'
BENCHMARK = Path(__file__).with_name('dn500_closed_end.json')
MESH = Path(__file__).resolve().parents[2]/'models'/'CalculiX'/'pipe_dn500_508x10_L3000.inp'


def frd_fixture(*, displacement=(.1,-.2,.3), stress=(10.,20.,30.,4.,5.,6.), labels=None,
                geometry=(244.,0.,1500.), time=1., reaction=None):
    def row(values):
        return ' -1'+f'{1:10d}'+''.join(f'{v:12.5E}' for v in values)+'\n'
    text = '    2C'+f'{1:30d}'+'\n'+row(geometry)+' -3\n'
    stress_labels = labels or ['SXX','SYY','SZZ','SXY','SYZ','SZX']
    datasets = [('DISP',['D1','D2','D3'],displacement),('STRESS',stress_labels,stress)]
    if reaction is not None:
        datasets.append(('FORC',['F1','F2','F3'],reaction))
    for name, components, values in datasets:
        text += f'  100CL  101 {time}        1                     0    1           1\n'
        text += f' -4  {name:<12}{len(components)}    1\n'
        text += ''.join(f' -5  {label:<8}    1\n' for label in components)
        text += row(values)+' -3\n'
    return text+' 9999\n'


class ResultParserTests(unittest.TestCase):
    def parse(self,text):
        with tempfile.TemporaryDirectory() as directory:
            p=Path(directory)/'test.frd'
            p.write_text(text,encoding='ascii')
            return parse_calculix_results(None,p)

    def test_FRD01_geometry_is_never_displacement(self):
        result=self.parse(frd_fixture())
        self.assertAlmostEqual(result.max_displacement_mm,math.sqrt(.14))
        self.assertLess(result.max_displacement_mm,1)

    def test_FRD02_fixed_width_adjacent_negative_fields(self):
        result=self.parse(frd_fixture(displacement=(-1.,-2.,-3.)))
        self.assertAlmostEqual(result.max_displacement_mm,math.sqrt(14))

    def test_FRD03_von_mises_includes_every_shear(self):
        result=self.parse(frd_fixture(stress=(0.,0.,0.,1.,2.,3.)))
        self.assertAlmostEqual(result.max_von_mises_stress_MPa,math.sqrt(42))

    def test_FRD04_component_labels_govern_order(self):
        a=self.parse(frd_fixture())
        b=self.parse(frd_fixture(stress=(30.,20.,10.,6.,5.,4.),labels=['SZZ','SYY','SXX','SZX','SYZ','SXY']))
        self.assertEqual(a.nodes[0].stress_MPa,b.nodes[0].stress_MPa)

    def test_FRD05_hoop_is_coordinate_transformation(self):
        result=self.parse(frd_fixture(geometry=(1.,1.,0.),stress=(10.,20.,30.,4.,0.,0.)))
        self.assertAlmostEqual(result.hoop_stress_MPa,11.)
        self.assertEqual(result.axial_stress_MPa,30.)

    def test_FRD06_missing_stress_rejected(self):
        text=frd_fixture().split(' -4  STRESS')[0]
        with self.assertRaises(CalculiXResultError): self.parse(text)

    def test_FRD07_truncated_last_dataset_rejected(self):
        text=frd_fixture().rsplit(' -3',1)[0]
        with self.assertRaises(CalculiXResultError): self.parse(text)

    def test_FRD08_duplicate_node_rejected(self):
        text=frd_fixture()
        row=next(line for line in text.splitlines() if line.startswith(' -1'))
        with self.assertRaises(CalculiXResultError): self.parse(text.replace(row,row+'\n'+row,1))

    def test_FRD09_mismatched_node_ids_rejected(self):
        text=frd_fixture()
        offset=text.index(' -4  STRESS')
        text=text[:offset]+text[offset:].replace(' -1         1',' -1         2')
        with self.assertRaises(CalculiXResultError): self.parse(text)

    def test_FRD10_nonfinite_rejected(self):
        with self.assertRaises(CalculiXResultError):
            self.parse(frd_fixture().replace(' 1.00000E-01','         NaN',1))

    def test_FRD11_missing_component_rejected(self):
        with self.assertRaises(CalculiXResultError): self.parse(frd_fixture(stress=(1.,2.,3.)))

    def test_FRD12_latest_time_is_selected(self):
        text=frd_fixture(time=.5).replace(' 9999\n','')
        text+=frd_fixture(displacement=(1.,2.,3.),time=1.).split(' -3\n',1)[1]
        self.assertAlmostEqual(self.parse(text).max_displacement_mm,math.sqrt(14))

    def test_FRD13_incomplete_latest_time_does_not_use_old_result(self):
        text=frd_fixture(time=.5).replace(' 9999\n','')
        text+=frd_fixture(time=1.).split(' -3\n',1)[1].split(' -4  STRESS')[0]
        with self.assertRaises(CalculiXResultError): self.parse(text)

    def test_FRD14_missing_end_marker_rejected(self):
        with self.assertRaises(CalculiXResultError): self.parse(frd_fixture().replace(' 9999\n',''))

    def test_FRD15_curved_pipe_no_false_cylindrical_hoop(self):
        with tempfile.TemporaryDirectory() as directory:
            p=Path(directory)/'test.frd'
            p.write_text(frd_fixture())
            result=parse_calculix_results(None,p,cylindrical=False)
            self.assertIsNone(result.hoop_stress_MPa)
            self.assertIsNone(result.nodes[0].radial_displacement_mm)

    def test_FRD16_principal_stress_eigenvalues(self):
        values = principal_stresses(10., 20., 30., 4., 5., 6.)
        self.assertEqual(tuple(sorted(values, reverse=True)), values)
        self.assertAlmostEqual(sum(values), 60., places=10)

    def test_FRD17_reaction_force_dataset_and_label_order(self):
        with tempfile.TemporaryDirectory() as directory:
            p = Path(directory) / 'test.frd'
            p.write_text(frd_fixture(reaction=(1., 2., 3.)), encoding='ascii')
            result = parse_calculix_results(None, p)
            self.assertEqual(result.nodes[0].reaction_force_N, (1., 2., 3.))

    def test_FRD18_reaction_force_is_optional_for_old_results(self):
        result = self.parse(frd_fixture())
        self.assertIsNone(result.nodes[0].reaction_force_N)

    def test_DAT01_real_header_and_tensor_shear(self):
        with tempfile.TemporaryDirectory() as directory:
            p=Path(directory)/'job.dat'
            p.write_text('displacements (vx,vy,vz) for set ALL and time 1\n\n1 .1 .2 .3\n\n'
                         'stresses (elem, integ.pnt.,sxx,syy,szz,sxy,sxz,syz) for set ALL and time 1\n\n'
                         '1 1 0 0 0 1 3 2\n2 1 0 0 0 4 6 5\n')
            r=parse_calculix_results(p,None)
            self.assertAlmostEqual(r.max_displacement_mm,math.sqrt(.14))
            self.assertAlmostEqual(r.max_von_mises_stress_MPa,math.sqrt(3*(16+25+36)))
            self.assertIsNone(r.hoop_stress_MPa)

    def test_DAT02_numeric_noise_is_ignored(self):
        with tempfile.TemporaryDirectory() as directory:
            p=Path(directory)/'job.dat'
            p.write_text('1 2 3 4 5 6 7 8\nSTRESS 1 2 3 4 5 6\n')
            r=parse_calculix_results(p,None)
            self.assertIsNone(r.max_von_mises_stress_MPa)


class AdapterTests(unittest.TestCase):
    def setUp(self):
        self.settings=ParameterSettings.from_file(BENCHMARK)
        self.temporary=tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.adapter=CalculiXAdapter(self.settings,work_directory=self.temporary.name)

    def test_INP01_real_mesh_contract(self):
        m=read_mesh(MESH)
        self.assertEqual((len(m.nodes),len(m.elements)),(2112,1440))
        self.assertEqual(len(m.surfaces['INNER_WALL']),480)

    def test_INP02_deck_has_safe_include_and_closed_end_load(self):
        text=self.adapter.build_input_deck().read_text()
        self.assertIn('*INCLUDE, INPUT=pipe_pressure_mesh.inp',text)
        self.assertIn('P1, -47.8200803213',text)
        self.assertIn('left_end, 3, 3, 0.',text)
        self.assertNotIn('left_end, 1, 3',text)
        self.assertNotIn(str(MESH.parent),text)
        self.assertIn('*NODE FILE\nU\nRF', text)

    def test_INP03_configured_displacement_is_honored(self):
        case=self.settings.active_load_case()
        case.update(boundary_mode='configured',boundary_conditions=[dict(bc_id='B',target_set='left_end',type='displacement',ux_mm=.25,uy_mm=None,uz_mm=0)])
        text=self.adapter.build_input_deck().read_text()
        self.assertIn('LEFT_END, 1, 1, 0.25',text)
        self.assertNotIn('LEFT_END, 2, 2',text)
        self.assertNotIn('Closed-end equivalent',text)

    def test_INP04_mutated_invalid_material_revalidated(self):
        self.settings.config['material']['elastic_modulus_MPa']=-1
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP05_missing_mesh(self):
        self.settings.config['model']['model_file']='missing.inp'
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP06_missing_surface(self):
        self.settings.active_load_case()['pressure_faces']=['absent']
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP07_multiple_active_cases_rejected(self):
        self.settings.config['load_cases'].append(copy.deepcopy(self.settings.active_load_case()))
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP08_no_active_case_rejected(self):
        self.settings.active_load_case()['active']=False
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP09_job_path_traversal_rejected(self):
        for name in ('../x','a b','a&b','..','中文'):
            with self.subTest(name=name),self.assertRaises(CalculiXInputError): self.adapter.build_input_deck(name)

    def test_INP10_mesh_dimensions_must_match(self):
        self.settings.config['model']['length_mm']=2000
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP11_unsupported_nonlinear_rejected(self):
        self.settings.config['analysis']['nonlinear']=True
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP12_wrong_units_rejected(self):
        self.settings.config['project']['unit_system']='SI'
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP13_reference_does_not_ignore_user_constraints(self):
        self.settings.active_load_case()['boundary_conditions']=[dict(bc_id='B',target_set='left_end',type='displacement',ux_mm=0,uy_mm=0,uz_mm=0)]
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP14_duplicate_surface_rejected(self):
        self.settings.active_load_case()['pressure_faces']=['inner_wall','inner_wall']
        with self.assertRaises(CalculiXInputError): self.adapter.build_input_deck()

    def test_INP17_elbow_cannot_use_closed_end_reference(self):
        self.settings.config['model']['model_type'] = 'elbow'
        self.settings.active_load_case()['boundary_mode'] = 'closed_end_reference'
        with self.assertRaisesRegex(CalculiXInputError, 'straight solid_pipe'):
            self.adapter.build_input_deck()

    def test_INP18_elbow_requires_explicit_pressure_end_faces(self):
        case = self.settings.active_load_case()
        self.settings.config['model']['model_type'] = 'elbow'
        case.update(
            boundary_mode='configured',
            pressure_faces=['inner_wall'],
            boundary_conditions=[
                dict(bc_id='B', target_set='left_end', type='displacement',
                     ux_mm=0.0, uy_mm=0.0, uz_mm=0.0)
            ],
        )
        with self.assertRaisesRegex(CalculiXInputError, 'pressure_end_faces'):
            self.adapter.build_input_deck()

    def configure_tee_ends(self):
        case = self.settings.active_load_case()
        self.settings.config['model']['model_type'] = 'tee'
        alias_mesh = Path(self.temporary.name) / 'tee_alias_mesh.inp'
        alias_mesh.write_text(
            MESH.read_text(encoding='utf-8')
            + '*SURFACE, TYPE=ELEMENT, NAME=left_end\n1, S1\n'
            + '*SURFACE, TYPE=ELEMENT, NAME=right_end\n2, S1\n',
            encoding='utf-8',
        )
        self.settings.config['model']['model_file'] = str(alias_mesh)
        case.update(
            boundary_mode='configured',
            pressure_faces=['inner_wall', 'left_end', 'right_end'],
            pressure_end_faces=['left_end', 'right_end'],
            pressure_end_sections={
                'left_end': dict(condition='closed', inner_diameter_mm=488., outer_diameter_mm=508.),
                'right_end': dict(condition='closed', inner_diameter_mm=90., outer_diameter_mm=100.),
            },
            boundary_conditions=[
                dict(bc_id='B', target_set='left_end', type='displacement',
                     ux_mm=0.0, uy_mm=0.0, uz_mm=0.0)
            ],
        )
        return case

    def test_INP19_tee_configured_mode_writes_explicit_end_pressure(self):
        self.configure_tee_ends()
        text = self.adapter.build_input_deck().read_text()
        self.assertIn('Explicit pressure end surfaces: LEFT_END, RIGHT_END', text)
        self.assertNotIn('Closed-end equivalent', text)
        self.assertIn('LEFT_END', text)
        self.assertIn('RIGHT_END', text)
        loads = text.split('*DLOAD\n', 1)[1].split('*NODE FILE', 1)[0]
        self.assertIn('1, P1, -47.8200803213', loads)
        self.assertIn('2, P1, -17.0526315789', loads)
        self.assertNotIn('1, P1, 4\n', loads)

    def test_INP20_end_section_is_required(self):
        case = self.configure_tee_ends()
        del case['pressure_end_sections']['right_end']
        with self.assertRaisesRegex(CalculiXInputError, 'each pressure_end_faces'):
            self.adapter.build_input_deck()

    def test_INP21_invalid_end_diameters_rejected(self):
        case = self.configure_tee_ends()
        for inner, outer in [(100, 100), (101, 100), (0, 100), (True, 100), (float('nan'), 100), (90, float('inf'))]:
            with self.subTest(inner=inner, outer=outer):
                case['pressure_end_sections']['right_end'].update(inner_diameter_mm=inner, outer_diameter_mm=outer)
                with self.assertRaises(CalculiXInputError):
                    self.adapter.build_input_deck()

    def test_INP22_open_end_has_no_cap_load(self):
        case = self.configure_tee_ends()
        case['pressure_end_sections']['right_end'] = dict(condition='open')
        text = self.adapter.build_input_deck().read_text()
        loads = text.split('*DLOAD\n', 1)[1].split('*NODE FILE', 1)[0]
        self.assertIn('Open end RIGHT_END: no end-cap thrust', loads)
        self.assertNotIn('2, P1,', loads)

    def test_INP23_overlapping_end_and_wall_faces_rejected(self):
        case = self.configure_tee_ends()
        case['pressure_faces'].append('end_alias')
        mesh = Path(self.settings.config['model']['model_file'])
        with mesh.open('a', encoding='utf-8') as stream:
            stream.write('*SURFACE, TYPE=ELEMENT, NAME=end_alias\n1, S1\n')
        with self.assertRaisesRegex(CalculiXInputError, 'Overlapping pressure'):
            self.adapter.build_input_deck()

    def test_INP24_end_must_be_listed_in_pressure_faces(self):
        case = self.configure_tee_ends()
        case['pressure_faces'].remove('right_end')
        with self.assertRaisesRegex(CalculiXInputError, 'also be listed'):
            self.adapter.build_input_deck()

    def test_INP25_unknown_end_condition_rejected(self):
        case = self.configure_tee_ends()
        case['pressure_end_sections']['right_end']['condition'] = 'automatic'
        with self.assertRaisesRegex(CalculiXInputError, 'condition open or closed'):
            self.adapter.build_input_deck()

    def test_INP26_null_end_faces_rejected(self):
        self.settings.active_load_case()['pressure_end_faces'] = None
        with self.assertRaises(CalculiXInputError):
            self.adapter.build_input_deck()

    def test_INP15_mesh_missing_connectivity_node_rejected(self):
        p=Path(self.temporary.name)/'bad.inp'
        p.write_text('*NODE\n1,0,0,0\n*ELEMENT,TYPE=C3D8,ELSET=ALL_ELEMENTS\n1,1,2,3,4,5,6,7,8\n')
        with self.assertRaises(MeshError): read_mesh(p)

    def test_INP16_nested_include_rejected(self):
        p=Path(self.temporary.name)/'bad.inp'
        p.write_text('*INCLUDE,INPUT=other.inp\n')
        with self.assertRaises(MeshError): read_mesh(p)

    def test_RUN01_missing_executable(self):
        self.adapter.executable='definitely_no_ccx_987.exe'
        with self.assertRaises(CalculiXExecutionError): self.adapter.run()

    @patch('calculix_solver.subprocess.run')
    def test_RUN02_nonzero_return_and_log(self,run):
        run.return_value=subprocess.CompletedProcess([],1,b'failed',b'detail')
        with patch.object(self.adapter,'_find_executable',return_value='ccx'),self.assertRaises(CalculiXExecutionError): self.adapter.run()
        self.assertIn('detail',(self.adapter.last_run_directory/'ccx.log').read_text())

    @patch('calculix_solver.subprocess.run')
    def test_RUN03_error_even_with_zero_exit(self,run):
        run.return_value=subprocess.CompletedProcess([],0,b'*ERROR input invalid\nJob finished',b'')
        with patch.object(self.adapter,'_find_executable',return_value='ccx'),self.assertRaises(CalculiXExecutionError): self.adapter.run()

    @patch('calculix_solver.subprocess.run')
    def test_RUN04_timeout_preserves_evidence(self,run):
        run.side_effect=subprocess.TimeoutExpired('ccx',.1,output=b'partial')
        with patch.object(self.adapter,'_find_executable',return_value='ccx'),self.assertRaises(CalculiXExecutionError): self.adapter.run()
        self.assertIn('TIMEOUT',(self.adapter.last_run_directory/'ccx.log').read_text())

    @patch('calculix_solver.subprocess.run')
    def test_RUN05_stale_result_cannot_mask_failure(self,run):
        (Path(self.temporary.name)/'pipe_pressure.frd').write_text(frd_fixture())
        run.return_value=subprocess.CompletedProcess([],0,b'Job finished',b'')
        with patch.object(self.adapter,'_find_executable',return_value='ccx'),self.assertRaises(CalculiXResultError): self.adapter.run()

    def test_RUN06_missing_result(self):
        with self.assertRaises(CalculiXResultError): self.adapter.read_results()

    def test_RUN07_unfinished_static_time_rejected(self):
        (Path(self.temporary.name)/'pipe_pressure.frd').write_text(frd_fixture(time=.5))
        with self.assertRaises(CalculiXResultError): self.adapter.read_results()

    def test_RUN09_requested_reaction_force_missing_is_e007(self):
        self.settings.config['analysis']['requested_outputs'].append('reaction_force')
        (Path(self.temporary.name)/'pipe_pressure.frd').write_text(frd_fixture())
        with self.assertRaisesRegex(CalculiXResultError, 'reaction force'):
            self.adapter.read_results()

    def test_RUN08_keep_files_true_retains_owned_directory(self):
        adapter=CalculiXAdapter(self.settings)
        target=adapter.work_directory
        adapter.close()
        self.assertTrue(target.is_dir())
        target.rmdir()

    def test_NUM01_thin_wall_outer_diameter(self):
        check=verify_against_thin_wall(self.settings,101.6,50.8)
        self.assertTrue(check.passed)
        self.assertEqual(check.hoop_stress_theory_MPa,101.6)

    def test_NUM02_incomplete_check_never_passes(self):
        self.assertFalse(verify_against_thin_wall(self.settings,101.6,None).passed)

    def test_NUM03_nonfinite_check_never_passes(self):
        self.assertFalse(verify_against_thin_wall(self.settings,float('nan'),50.8).passed)

    def test_NUM04_wrong_boundary_theory_inapplicable(self):
        self.settings.active_load_case()['boundary_mode']='configured'
        self.assertFalse(verify_against_thin_wall(self.settings,101.6,50.8).passed)

    def test_NUM05_zero_load_check(self):
        self.settings.active_load_case()['internal_pressure_MPa']=0
        self.assertTrue(verify_against_thin_wall(self.settings,0.,0.).passed)

    def test_CODE01_utilization_is_working_over_allowable(self):
        check = build_code_check(self.settings, 89.0)
        self.assertAlmostEqual(check['utilization_ratio'], 89.0 / 156.7)
        self.assertTrue(check['passed'])
        self.assertIn('持续载荷', check['stress_classification'])

    def test_CODE02_missing_allowable_is_not_pass(self):
        self.settings.config['material']['allowable_stress_MPa'] = 0.0
        check = build_code_check(self.settings, 1.0)
        self.assertIsNone(check['utilization_ratio'])
        self.assertFalse(check['passed'])
        self.assertIn('待定', check['note'])


@unittest.skipUnless(os.environ.get('CCX_EXECUTABLE'),'Set CCX_EXECUTABLE to run real CalculiX integration tests')
class RealCalculiXTests(unittest.TestCase):
    def test_REAL06_configured_end_thrust_matches_straight_reference(self):
        settings = ParameterSettings.from_file(BENCHMARK)
        mesh = read_mesh(MESH)
        supports, ends = closed_end_reference(mesh, settings.config['model'])
        with tempfile.TemporaryDirectory(prefix='ccx_end_test_') as directory:
            root = Path(directory)
            baseline = CalculiXAdapter(settings, work_directory=root/'reference',
                                      executable=os.environ['CCX_EXECUTABLE']).run()
            # Real straight mesh validates traction sign and area conversion.
            # It does not validate an elbow or tee geometry.
            extra, conditions = [], []
            for index, support in enumerate(supports):
                target, dof, _, value = [s.strip() for s in support.split(',')]
                if target.isdigit():
                    name = f'ANCHOR_{index}'
                    extra += [f'*NSET, NSET={name}', target]
                    target = name
                bc = dict(bc_id=f'B{index}', target_set=target, type='displacement',
                          ux_mm=None, uy_mm=None, uz_mm=None)
                bc[('ux_mm', 'uy_mm', 'uz_mm')[int(dof)-1]] = float(value)
                conditions.append(bc)
            for name, z in [('cap_left', 0.), ('cap_right', 3000.)]:
                extra += [f'*SURFACE, TYPE=ELEMENT, NAME={name}']
                for element, face in ends:
                    if all(abs(mesh.nodes[mesh.elements[element][1][i]][2]-z) < 1e-6 for i in HEX_FACES[face-1]):
                        extra.append(f'{element}, S{face}')
            fragment = root/'configured_mesh.inp'
            fragment.write_text(MESH.read_text(encoding='utf-8')+'\n'+'\n'.join(extra)+'\n', encoding='utf-8')
            settings.config['model']['model_file'] = str(fragment)
            settings.active_load_case().update(
                boundary_mode='configured', boundary_conditions=conditions,
                pressure_faces=['inner_wall', 'cap_left', 'cap_right'],
                pressure_end_faces=['cap_left', 'cap_right'],
                pressure_end_sections={name: dict(condition='closed', inner_diameter_mm=488., outer_diameter_mm=508.)
                                       for name in ('cap_left', 'cap_right')},
            )
            configured = CalculiXAdapter(settings, work_directory=root/'configured',
                                        executable=os.environ['CCX_EXECUTABLE']).run()
            for field in ('hoop_stress_MPa', 'axial_stress_MPa', 'max_displacement_mm', 'max_von_mises_stress_MPa'):
                self.assertAlmostEqual(getattr(configured, field)/getattr(baseline, field), 1., places=5)
            self.assertFalse(configured.reference_check['applicable'])

    def calculate(self,pressure=4.,modulus=210000.):
        settings=ParameterSettings.from_file(BENCHMARK)
        settings.active_load_case()['internal_pressure_MPa']=pressure
        settings.config['material']['elastic_modulus_MPa']=modulus
        # Exercise non-ASCII and spaces in configuration, mesh, output paths.
        with tempfile.TemporaryDirectory(prefix='ccx_test_') as directory:
            root=Path(directory)/'中文 路径'
            root.mkdir()
            mesh=root/'网格 模型.inp'
            mesh.write_bytes(MESH.read_bytes())
            settings.config['model']['model_file']=mesh.name
            config=root/'配置 文件.json'
            settings.save(config)
            with CalculiXAdapter.from_file(config,work_directory=root/'求解 结果',executable=os.environ['CCX_EXECUTABLE']) as adapter:
                result=adapter.run()
                self.assertTrue(Path(result.nodal_file).is_file())
                self.assertEqual(len(Path(result.nodal_file).read_text(encoding='utf-8-sig').splitlines()),2113)
                self.assertTrue(result.reference_check['passed'])
                with Path(result.nodal_file).open(encoding='utf-8-sig', newline='') as stream:
                    self.last_hoop_statuses={row['sigma_theta_status'] for row in csv.DictReader(stream)}
                return result

    def test_REAL01_dn500_lame_correctness(self):
        result=self.calculate()
        self.assertTrue(result.hoop_stress_applicable)
        self.assertLess(max(r['relative_error_percent'] for r in result.reference_check['metrics']),1.)
        self.assertAlmostEqual(result.section['sample_z_mm'],1500.)
        self.assertEqual(result.section['inner_node_count'],48)
        self.assertEqual(self.last_hoop_statuses, {'available'})

    def test_REAL02_pressure_linearity(self):
        a,b=self.calculate(4.),self.calculate(2.)
        self.assertAlmostEqual(a.hoop_stress_MPa/b.hoop_stress_MPa,2.,places=4)
        self.assertAlmostEqual(a.max_displacement_mm/b.max_displacement_mm,2.,places=4)

    def test_REAL03_modulus_scaling(self):
        a,b=self.calculate(modulus=210000.),self.calculate(modulus=105000.)
        self.assertAlmostEqual(a.hoop_stress_MPa/b.hoop_stress_MPa,1.,places=4)
        self.assertAlmostEqual(b.max_displacement_mm/a.max_displacement_mm,2.,places=4)

    def test_REAL04_zero_pressure(self):
        result=self.calculate(0.)
        self.assertAlmostEqual(result.max_displacement_mm,0.,places=10)
        self.assertAlmostEqual(result.max_von_mises_stress_MPa,0.,places=10)

    def test_REAL05_corrupt_deck_reports_real_solver_failure(self):
        settings=ParameterSettings.from_file(BENCHMARK)
        with tempfile.TemporaryDirectory() as directory:
            adapter=CalculiXAdapter(settings,work_directory=directory,executable=os.environ['CCX_EXECUTABLE'])
            original=adapter.build_input_deck
            def corrupt(*args,**kwargs):
                deck=original(*args,**kwargs)
                text=deck.read_text().replace('210000, 0.3','not_a_number, 0.3')
                deck.write_text(text,encoding='ascii')
                return deck
            with patch.object(adapter,'build_input_deck',side_effect=corrupt),self.assertRaises(CalculiXExecutionError):
                adapter.run()
            log=(adapter.last_run_directory/'ccx.log').read_text()
            self.assertGreater(len(log),0)


if __name__ == '__main__': unittest.main()
