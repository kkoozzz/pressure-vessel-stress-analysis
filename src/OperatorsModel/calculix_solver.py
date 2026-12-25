"""Portable CalculiX process adapter for the course pressure-pipe project."""
from __future__ import annotations
import argparse
import csv
import copy
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any, Sequence

# Windows embedded Python uses a fixed ._pth that omits the script directory.
# A source checkout must use its own sibling modules even with the bundled interpreter.
if __name__ == '__main__' and sys.flags.isolated:
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from parameter_settings import ParameterSettings, validate_config
from calculix_mesh import Mesh, MeshError, closed_end_reference, face_center, identifier, read_mesh
from calculix_results import CalculiXError, CalculiXResultError, ParsedResults, parse_calculix_results
from pipe_solver import PipePressureSolver
from pressure_result import PressureResultCorruptError, PressureResultInputError, read_pressure_result



class CalculiXInputError(CalculiXError):
    code = 'PV-E005'


class CalculiXExecutionError(CalculiXError):
    code = 'PV-E006'


def _ascii_staging_candidates(work_directory):
    """Candidate bases for CalculiX ASCII staging, most preferred first."""
    candidates = []
    seen = set()

    def add(value):
        if not value:
            return
        try:
            path = Path(value)
        except TypeError:
            return
        key = str(path)
        if key not in seen:
            seen.add(key)
            candidates.append(path)

    add(os.environ.get('PV_ASCII_TEMP'))
    try:
        add(tempfile.gettempdir())
    except Exception:
        pass
    if os.name == 'nt':
        # Try the 8.3 short form of %TEMP% when available (always ASCII).
        try:
            import ctypes
            buf = ctypes.create_unicode_buffer(2048)
            if ctypes.windll.kernel32.GetShortPathNameW(str(Path(tempfile.gettempdir())), buf, 2048):
                add(buf.value)
        except Exception:
            pass
    for key in ('ProgramData', 'PUBLIC'):
        value = os.environ.get(key)
        if value:
            add(Path(value) / 'PVStress' / 'tmp')
    system_drive = os.environ.get('SystemDrive')
    if system_drive:
        add(Path(system_drive + os.sep) / 'PVStress' / 'tmp')
    if work_directory:
        anchor = Path(work_directory).anchor
        if anchor:
            add(Path(anchor) / 'PVStress_tmp')
    return candidates


def _make_ascii_stage(work_directory) -> Path:
    """Create a unique staging directory whose path is pure ASCII.

    Chinese Windows user profiles put %TEMP% under a non-ASCII path; CalculiX's
    Fortran file handling cannot use it. Fall back to a writable ASCII base such
    as %ProgramData%/PVStress/tmp instead of failing the solve.
    """
    for base in _ascii_staging_candidates(work_directory):
        if not str(base).isascii():
            continue
        try:
            base.mkdir(parents=True, exist_ok=True)
            stage = Path(tempfile.mkdtemp(prefix='pv_ccx_', dir=str(base)))
        except OSError:
            continue
        if str(stage).isascii():
            return stage
    raise CalculiXExecutionError('Set TEMP to a writable ASCII path for CalculiX staging')


def _station_m(model: dict, x: float, y: float, z: float) -> float:
    """Project onto the closest straight or circular part of PVUI's XZ path."""
    if model.get('model_type') not in ('elbow', 'tee') or not model.get('bend_radius_mm'):
        return max(0., z) / 1000.
    end = float(model.get('straight_length_mm') or 0.)
    radius = float(model['bend_radius_mm'])
    angle = math.radians(float(model.get('bend_angle_deg', 90.)))
    count = int(model.get('bend_count', 1))
    gap = float(model.get('bend_spacing_mm') or 0.)
    if (count not in (1, 2, 3) or not all(map(math.isfinite, (end, radius, angle, gap)))
            or min(end, radius, angle) <= 0 or angle > math.pi or (count > 1 and gap <= 0)):
        raise CalculiXInputError('Invalid pressure mapping path geometry')

    # Same planar layout as PVGeometry/PVModelPath.cpp. The Y distance
    # is common to every candidate and does not change the nearest point.
    px = pz = phi = station = 0.
    best = (math.inf, 0.)
    for i in range(count + 1):
        length = end if i in (0, count) else gap
        dx, dz = math.sin(phi), math.cos(phi)
        along = min(length, max(0., (x-px)*dx + (z-pz)*dz))
        distance = math.hypot(x-px-along*dx, z-pz-along*dz)
        best = min(best, (distance, station + along))
        px, pz = px + length*dx, pz + length*dz
        station += length
        if i == count:
            break
        cx, cz = px + radius*dz, pz - radius*dx
        delta = (math.atan2(z-cz, cx-x) - phi) % math.tau
        # Adjacent straights already include both arc endpoints.
        if delta <= angle:
            distance = abs(math.hypot(x-cx, z-cz) - radius)
            best = min(best, (distance, station + radius*delta))
        phi += angle
        station += radius*angle
        px, pz = cx - radius*math.cos(phi), cz + radius*math.sin(phi)
    # Snap round-off in exported end-plane coordinates to the exact station.
    return (station if abs(best[1] - station) < 1e-6 else best[1]) / 1000.


def _profile_points(case: dict) -> list[tuple[float, float]]:
    raw = case.get('pressure_profile')
    if raw is None:
        return []
    if not isinstance(raw, dict) or not isinstance(raw.get('points'), list) or not raw['points']:
        raise CalculiXInputError('pressure_profile requires a non-empty points list')
    pts_raw = raw['points']
    pts = []
    for item in pts_raw:
        if not isinstance(item, dict):
            raise CalculiXInputError('pressure_profile.points entries must be objects')
        s = item.get('s_m', item.get('x_m'))
        p = item.get('p_g_MPa', item.get('p_MPa'))
        if s is None or p is None:
            raise CalculiXInputError('pressure_profile point requires s_m and p_g_MPa')
        try:
            sf, pf = float(s), float(p)
        except (TypeError, ValueError) as exc:
            raise CalculiXInputError('pressure_profile values must be numeric') from exc
        if not (math.isfinite(sf) and math.isfinite(pf)):
            raise CalculiXInputError('pressure_profile values must be finite')
        pts.append((sf, max(0.0, pf)))
    pts.sort(key=lambda t: t[0])
    return pts


def _build_pressure_profile(pts: list[tuple[float, float]], model: dict, mesh: Mesh):
    if len(pts) == 1:
        const_p = pts[0][1]
        return lambda element, face: const_p
    stations = [p[0] for p in pts]
    values = [p[1] for p in pts]

    def pressure_for(element: int, face: int) -> float:
        s = _station_m(model, *face_center(mesh, element, face))
        if s <= stations[0]:
            return values[0]
        if s >= stations[-1]:
            return values[-1]
        lo, hi = 0, len(stations) - 1
        while hi - lo > 1:
            mid = (lo + hi) // 2
            if stations[mid] <= s:
                lo = mid
            else:
                hi = mid
        span = stations[hi] - stations[lo]
        if span <= 1e-15:
            return values[lo]
        t = (s - stations[lo]) / span
        return values[lo] + t * (values[hi] - values[lo])

    return pressure_for


_PRESSURE_MARKER = '** PV_PRESSURE_MPa '


def _read_applied_pressure(deck: Path) -> dict:
    """Read the job's net pressure before end-cap area conversion, never a later CSV."""
    unknown = dict(source='unknown', uniform_MPa=None, min_MPa=None, max_MPa=None)
    if not deck.is_file():
        return unknown
    try:
        with deck.open('rb') as stream:
            line = stream.readline(256)
        if not line.startswith(_PRESSURE_MARKER.encode()):
            return unknown  # Legacy deck without a pressure record.
        source, low, high = line.decode('ascii')[len(_PRESSURE_MARKER):].split()
        low, high = float(low), float(high)
        if (source not in ('configuration', 'pressure_result', 'pressure_profile')
                or not 0 <= low <= high < math.inf or (source != 'pressure_profile' and low != high)):
            raise ValueError('invalid pressure range or source')
    except (OSError, ValueError) as exc:
        raise CalculiXResultError('PV-E007 Invalid input deck pressure record') from exc
    return dict(source=source, uniform_MPa=low if low == high else None, min_MPa=low, max_MPa=high)


@dataclass(frozen=True)
class TheoreticalCheck:
    hoop_stress_theory_MPa: float | None
    axial_stress_theory_MPa: float | None
    hoop_stress_calculix_MPa: float | None
    axial_stress_calculix_MPa: float | None
    hoop_relative_error_percent: float | None
    axial_relative_error_percent: float | None
    tolerance_percent: float
    passed: bool
    note: str = ''
    applicable: bool = False


@dataclass(frozen=True)
class CalculiXResult:
    job_name: str
    work_directory: str
    dat_file: str
    frd_file: str
    max_displacement_mm: float
    max_von_mises_stress_MPa: float
    hoop_stress_MPa: float | None
    hoop_stress_applicable: bool
    axial_stress_MPa: float | None
    theory_check: TheoreticalCheck
    reference_check: dict
    section: dict
    nodal_file: str
    time: float
    principal_stress_extrema_MPa: dict
    reaction_force_summary_N: dict
    code_check: dict
    applied_pressure: dict

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)

    def save(self, path: str | os.PathLike[str]) -> None:
        target = Path(path)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(json.dumps(self.to_dict(), ensure_ascii=False, indent=2, allow_nan=False)+'\n', encoding='utf-8')


def _job_name(value: str) -> str:
    if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_]{0,39}', value):
        raise CalculiXInputError('Job name must be 1-40 ASCII letters, digits or underscores, starting with a letter')
    return value


def relative_error(actual: float | None, expected: float) -> float | None:
    if actual is None or not math.isfinite(actual):
        return None
    if expected == 0:
        return 0. if abs(actual) < 1e-9 else None
    return abs(actual-expected)/abs(expected)*100


def verify_against_thin_wall(settings: ParameterSettings, hoop_calculix: float | None,
                             axial_calculix: float | None, *, tolerance_percent: float = 5.) -> TheoreticalCheck:
    if not math.isfinite(tolerance_percent) or tolerance_percent <= 0:
        raise ValueError('Tolerance must be finite and positive')
    model = settings.config['model']
    p = float(settings.active_load_case()['internal_pressure_MPa'])
    # Preserve the repository requirement's OUTER-diameter convention.
    d, t = float(model['outer_diameter_mm']), float(model['wall_thickness_mm'])
    hoop, axial = p*d/(2*t), p*d/(4*t)
    eh, ea = relative_error(hoop_calculix,hoop), relative_error(axial_calculix,axial)
    applicable = (settings.active_load_case().get('boundary_mode') == 'closed_end_reference'
                  and model.get('model_type') == 'solid_pipe' and t/d <= .1
                  and settings.config['validation'].get('enable_thin_wall_theory_check', False))
    passed = applicable and eh is not None and ea is not None and max(eh,ea) <= tolerance_percent
    note = 'Outer-diameter thin-wall approximation. Lamé is the primary 3D reference.'
    if not applicable:
        note += ' Not applicable to this boundary mode, model, thickness or disabled check.'
    if eh is None or ea is None:
        note += ' Incomplete/non-finite stress values.'
    return TheoreticalCheck(hoop,axial,hoop_calculix,axial_calculix,eh,ea,tolerance_percent,passed,note,applicable)


def verify_against_lame(settings: ParameterSettings, parsed: ParsedResults, tolerance: float = 5.) -> dict:
    applicable = (settings.active_load_case().get('boundary_mode') == 'closed_end_reference'
                  and settings.config['model'].get('model_type') == 'solid_pipe')
    reference = PipePressureSolver(settings,samples=2).solve()
    inner, outer = reference.points
    expected = {'inner_hoop_MPa': inner.hoop_stress_MPa, 'outer_hoop_MPa': outer.hoop_stress_MPa,
                'axial_MPa': inner.axial_stress_MPa, 'outer_radial_displacement_mm': outer.displacement_mm,
                'inner_von_mises_MPa': inner.von_mises_stress_MPa}
    rows = []
    for key, theory in expected.items():
        actual = parsed.section.get(key)
        error = relative_error(actual, theory)
        rows.append(dict(metric=key, reference=theory, actual=actual, relative_error_percent=error,
                         passed=applicable and error is not None and error <= tolerance))
    return dict(method='Lame closed ends, zero external pressure, linear elasticity', applicable=applicable,
                tolerance_percent=tolerance, passed=applicable and all(r['passed'] for r in rows), metrics=rows)


def build_code_check(settings: ParameterSettings, working_stress_MPa: float) -> dict:
    """Build the documented sustained-load equivalent-stress check."""
    material = settings.config.get('material', {})
    try:
        allowable = float(material.get('allowable_stress_MPa', 0.0))
    except (TypeError, ValueError):
        allowable = 0.0
    ratio = working_stress_MPa / allowable if allowable > 0.0 else None
    result = {
        'standard': material.get('allowable_source') or material.get('code') or '配置的材料许用应力',
        'stress_classification': '持续载荷等效应力（简化校核）',
        'working_stress_MPa': working_stress_MPa,
        'allowable_stress_MPa': allowable,
        'utilization_ratio': ratio,
        'passed': bool(ratio is not None and math.isfinite(ratio) and ratio <= 1.0),
        'formula': 'S_L = sigma_eq,max; utilization = S_L / [sigma]',
        'note': '已实现持续载荷简化校核，未覆盖二次应力和峰值应力分类',
    }
    if ratio is None:
        result['note'] += '；许用应力缺失或不大于零，结果为待定'
    return result


class CalculiXAdapter:
    def __init__(self, settings: ParameterSettings, *, work_directory: str | os.PathLike[str] | None = None,
                 executable: str = 'ccx', keep_files: bool = True, tolerance_percent: float = 5.,
                 timeout_seconds: float = 1800., pressure_result_csv: str | os.PathLike[str] | None = None,
                 pressure_result_metadata: str | os.PathLike[str] | None = None):
        if not math.isfinite(tolerance_percent) or tolerance_percent <= 0:
            raise ValueError('Tolerance must be finite and positive')
        if not math.isfinite(timeout_seconds) or timeout_seconds <= 0:
            raise ValueError('Timeout must be finite and positive')
        self.settings, self.executable = settings, executable
        self.keep_files, self.tolerance_percent, self.timeout_seconds = keep_files, tolerance_percent, timeout_seconds
        self.pressure_result_csv = Path(pressure_result_csv) if pressure_result_csv else None
        self.pressure_result_metadata = Path(pressure_result_metadata) if pressure_result_metadata else None
        self.work_directory = Path(work_directory).resolve() if work_directory else Path(tempfile.mkdtemp(prefix='pv_results_'))
        self.work_directory.mkdir(parents=True,exist_ok=True)
        self.last_run_directory: Path | None = None
        self._owned = work_directory is None

    @classmethod
    def from_file(cls, path: str | os.PathLike[str], **kwargs: Any) -> 'CalculiXAdapter':
        return cls(ParameterSettings.from_file(path), **kwargs)

    def _pressure_MPa(self) -> float:
        """Resolve the structural pressure from the fluid result contract."""
        if self.pressure_result_csv is None:
            return float(self.settings.active_load_case()['internal_pressure_MPa'])
        try:
            result = read_pressure_result(
                self.pressure_result_csv,
                metadata_path=self.pressure_result_metadata,
            )
            return result.uniform_pressure_MPa()
        except PressureResultInputError as exc:
            raise CalculiXInputError(str(exc)) from exc
        except PressureResultCorruptError as exc:
            raise CalculiXResultError(str(exc)) from exc

    def close(self) -> None:
        if self._owned and not self.keep_files and self.work_directory.is_dir():
            shutil.rmtree(self.work_directory)
            self._owned = False

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def _model_path(self) -> Path:
        path = Path(self.settings.config['model']['model_file'])
        base = getattr(self.settings, 'source_directory', Path.cwd())
        candidate = path if path.is_absolute() else base / path
        if not candidate.is_file():
            raise CalculiXInputError(f'Mesh file does not exist {candidate}')
        return candidate.resolve()

    def build_input_deck(self, job_name: str = 'pipe_pressure', *, directory: Path | None = None) -> Path:
        _job_name(job_name)
        try:
            validate_config(self.settings.config)  # Revalidate mutable settings before every job.
            c = self.settings.config
            if c['project']['unit_system'] != 'N-mm-MPa':
                raise CalculiXInputError('Only N-mm-MPa is supported')
            a = c['analysis']
            if a['analysis_type'] != 'static_linear' or a['large_deformation'] or a['nonlinear']:
                raise CalculiXInputError('This adapter supports small-deformation static linear elasticity')
            if not set(a['requested_outputs']) <= {'displacement','stress_tensor','von_mises_stress',
                                                   'principal_stress','reaction_force'}:
                raise CalculiXInputError('Unsupported requested output')
            active = [case for case in c['load_cases'] if case.get('active') is True]
            if len(active) != 1:
                raise CalculiXInputError('Exactly one active load case is required per job')
            case, model, material = active[0], c['model'], c['material']
            source = self._model_path()
            mesh = read_mesh(source)
            if 'PV_ALL_NODES' in mesh.nsets:
                raise CalculiXInputError('PV_ALL_NODES is reserved for the adapter')
            pressure_faces = [identifier(s) for s in case['pressure_faces']]
            if len(set(pressure_faces)) != len(pressure_faces):
                raise CalculiXInputError('Duplicate pressure surfaces')
            pressure_end_faces = [identifier(s) for s in case.get('pressure_end_faces', [])]
            if len(set(pressure_end_faces)) != len(pressure_end_faces):
                raise CalculiXInputError('Duplicate pressure end surfaces')
            # Each listed surface is a material annulus at a truncated pipe end.
            # Positive DLOAD pressure points inward. A closed-end thrust needs
            # outward traction with magnitude p * bore area / annular area.
            end_sections = case.get('pressure_end_sections', {})
            if not isinstance(end_sections, dict):
                raise CalculiXInputError('pressure_end_sections must be an object')
            section_by_surface = {identifier(name): section for name, section in end_sections.items()}
            if len(section_by_surface) != len(end_sections) or set(section_by_surface) != set(pressure_end_faces):
                raise CalculiXInputError('pressure_end_sections must describe each pressure_end_faces surface exactly once')
            end_factors = {}
            for surface, section in section_by_surface.items():
                if not isinstance(section, dict) or section.get('condition') not in {'open', 'closed'}:
                    raise CalculiXInputError('Each pressure end section needs condition open or closed')
                if section['condition'] == 'open':
                    end_factors[surface] = 0.
                    continue
                diameters = [section.get(key) for key in ('inner_diameter_mm', 'outer_diameter_mm')]
                if any(isinstance(d, bool) or not isinstance(d, (int, float)) or not math.isfinite(d) for d in diameters):
                    raise CalculiXInputError('Closed pressure end diameters must be finite numbers')
                inner, outer = map(float, diameters)
                if not 0 < inner < outer:
                    raise CalculiXInputError('Closed pressure end diameters require 0 < inner < outer')
                factor = (inner / (outer-inner)) * (inner / outer) / (1+inner / outer)
                if not math.isfinite(factor):
                    raise CalculiXInputError('Invalid pressure end area ratio')
                end_factors[surface] = factor
            for surface in pressure_faces:
                if not mesh.surfaces.get(surface):
                    raise CalculiXInputError(f'Missing pressure surface {surface}')
            mode = case.get('boundary_mode','configured')
            ends = []
            if mode == 'closed_end_reference':
                if pressure_end_faces:
                    raise CalculiXInputError('Reference mode determines its own ends and cannot use pressure_end_faces')
                if case['boundary_conditions']:
                    raise CalculiXInputError('Automatic reference mode requires an empty boundary_conditions list')
                if model.get('model_type') != 'solid_pipe':
                    raise CalculiXInputError('Reference mode supports straight solid_pipe only')
                if pressure_faces != [identifier(model['pressure_face_set'])]:
                    raise CalculiXInputError('Reference mode requires only the inner-wall pressure surface')
                boundary, ends = closed_end_reference(mesh,model)
                # Every loaded reference face must lie on the inner cylinder.
                from calculix_mesh import HEX_FACES
                ri = float(model['outer_diameter_mm'])/2-float(model['wall_thickness_mm'])
                for element, face in mesh.surfaces[pressure_faces[0]]:
                    nodes = mesh.elements[element][1]
                    if any(abs(math.hypot(*mesh.nodes[nodes[i]][:2])-ri) > ri*1e-7 for i in HEX_FACES[face-1]):
                        raise CalculiXInputError('Reference pressure surface is not on the inner radius')
            elif mode == 'configured':
                if model.get('model_type') in {'elbow', 'tee'}:
                    if not pressure_end_faces:
                        raise CalculiXInputError(
                            'Elbow and tee models require explicit pressure_end_faces in configured mode'
                        )
                missing_end_faces = [surface for surface in pressure_end_faces if surface not in pressure_faces]
                if missing_end_faces:
                    raise CalculiXInputError(
                        f'Pressure end surfaces must also be listed in pressure_faces: {missing_end_faces}'
                    )
                boundary = []
                constraints = {}
                for bc in case['boundary_conditions']:
                    target = identifier(bc['target_set'])
                    if target not in mesh.nsets or bc['type'] not in {'displacement','axial_support'}:
                        raise CalculiXInputError(f'Unknown boundary set or type {target}')
                    for dof, key in enumerate(('ux_mm','uy_mm','uz_mm'),1):
                        value = bc.get(key)
                        if value is not None:
                            if isinstance(value, bool) or not isinstance(value, (float,int)):
                                raise CalculiXInputError('Boundary value must be numeric')
                            value = float(value)
                            if not math.isfinite(value):
                                raise CalculiXInputError('Boundary value must be finite')
                            for node in mesh.nsets[target]:
                                old = constraints.setdefault((node,dof),value)
                                if old != value:
                                    raise CalculiXInputError('Conflicting displacement constraints')
                            boundary.append(f'{target}, {dof}, {dof}, {value:.12g}')
                if not boundary:
                    raise CalculiXInputError('No displacement constraints')
            else:
                raise CalculiXInputError(f'Unknown boundary mode {mode}')
            # Aliases must not apply the same element face more than once.
            loaded_faces = set()
            for surface in pressure_faces:
                for face in mesh.surfaces[surface]:
                    if face in loaded_faces:
                        raise CalculiXInputError('Overlapping pressure surfaces would duplicate or conflict with a load')
                    loaded_faces.add(face)
            directory = directory or self.work_directory
            directory.mkdir(parents=True,exist_ok=True)
            # Canonical standalone ASCII fragment avoids personal paths, spaces,
            # non-ASCII comments, and external include dependencies in solver input.
            mesh_name = f'{job_name}_mesh.inp'
            (directory/mesh_name).write_text('\n'.join(line for line in source.read_text(encoding='utf-8-sig').splitlines()
                                                       if not line.strip().startswith('**'))+'\n',encoding='ascii')
            points = _profile_points(case)
            if points:
                if self.pressure_result_csv is not None:
                    raise CalculiXInputError('Cannot combine pressure_profile with --pressure-result')
                pressure_source = 'pressure_profile'
                values = [p for _, p in points]
                low, high = min(values), max(values)
                face_pressure = _build_pressure_profile(points, model, mesh)
            else:
                pressure_source = 'pressure_result' if self.pressure_result_csv is not None else 'configuration'
                low = high = self._pressure_MPa()

                def face_pressure(element: int, face: int) -> float:
                    return low

            lines = [f'{_PRESSURE_MARKER}{pressure_source} {low} {high}',
                     '*HEADING','PV CalculiX static linear pressure job',f'*INCLUDE, INPUT={mesh_name}',
                     '*MATERIAL, NAME=PIPE_MATERIAL','*ELASTIC',
                     f"{float(material['elastic_modulus_MPa']):.12g}, {float(material['poisson_ratio']):.12g}",
                     '*SOLID SECTION, ELSET=ALL_ELEMENTS, MATERIAL=PIPE_MATERIAL',',',
                     '*NSET, NSET=PV_ALL_NODES']
            ids = sorted(mesh.nodes)
            lines += [', '.join(map(str,ids[i:i+16])) for i in range(0,len(ids),16)]
            lines += ['*STEP','*STATIC','1., 1.','*BOUNDARY',*boundary,'*DLOAD']
            if pressure_end_faces:
                lines += ['** Explicit pressure end surfaces: ' + ', '.join(pressure_end_faces)]
            for surface in pressure_faces:
                if surface in end_factors:
                    if section_by_surface[surface]['condition'] == 'open':
                        lines += [f'** Open end {surface}: no end-cap thrust']
                        continue
                    lines += [f'** Closed-end outward traction on annulus {surface}']
                    for element,face in mesh.surfaces[surface]:
                        traction = -face_pressure(element, face) * end_factors[surface]
                        if not math.isfinite(traction):
                            raise CalculiXInputError('Non-finite end-cap traction')
                        lines.append(f'{element}, P{face}, {traction:.12g}')
                    continue
                lines += [f'{element}, P{face}, {face_pressure(element, face):.12g}' for element,face in mesh.surfaces[surface]]
            if ends:
                ro, ri = float(model['outer_diameter_mm'])/2, float(model['outer_diameter_mm'])/2-float(model['wall_thickness_mm'])
                lines += ['** Closed-end equivalent tensile traction, outward at both annuli']
                for element,face in ends:
                    end_pressure = face_pressure(element, face)*ri*ri/(ro*ro-ri*ri)
                    lines.append(f'{element}, P{face}, {-end_pressure:.12g}')
            lines += ['*NODE FILE','U','RF','*EL FILE','S','*NODE PRINT, NSET=PV_ALL_NODES','U',
                      '*EL PRINT, ELSET=ALL_ELEMENTS','S','*END STEP']
            deck = directory/f'{job_name}.inp'
            deck.write_text('\n'.join(lines)+'\n',encoding='ascii')
            return deck
        except (ValueError, KeyError, IndexError, TypeError, OSError) as exc:
            raise CalculiXInputError(f'Invalid input {exc}') from exc

    def _find_executable(self) -> str:
        found = shutil.which(self.executable)
        if found:
            return str(Path(found).resolve())
        raise CalculiXExecutionError(f'PV-E004 CalculiX unavailable {self.executable}')

    def run(self, job_name: str = 'pipe_pressure') -> CalculiXResult:
        _job_name(job_name)
        executable = self._find_executable()
        # Unique directories prevent stale results from a previous job being used.
        output = Path(tempfile.mkdtemp(prefix=f'{job_name}_',dir=self.work_directory))
        self.last_run_directory = output
        # CalculiX's Fortran file handling needs an ASCII staging path on Windows.
        stage = _make_ascii_stage(self.work_directory)
        try:
            self.build_input_deck(job_name,directory=stage)
            try:
                result = subprocess.run([executable,'-i',job_name],cwd=stage,capture_output=True,
                                        timeout=self.timeout_seconds)
                stdout, stderr = result.stdout, result.stderr
            except subprocess.TimeoutExpired as exc:
                stdout, stderr = exc.stdout or b'', exc.stderr or b''
                (stage/'ccx.log').write_bytes(stdout+b'\nSTDERR\n'+stderr+b'\nTIMEOUT\n')
                for file in stage.iterdir():
                    if file.is_file():
                        shutil.copyfile(file,output/file.name)
                raise CalculiXExecutionError(f'PV-E006 CalculiX timed out after {self.timeout_seconds:g} seconds. Logs {output}') from exc
            except OSError as exc:
                (output/'ccx.log').write_text(str(exc),encoding='utf-8')
                raise CalculiXExecutionError(f'PV-E006 Cannot start CalculiX {exc}') from exc
            text = stdout.decode('utf-8',errors='replace')+'\nSTDERR\n'+stderr.decode('utf-8',errors='replace')
            (stage/'ccx.log').write_bytes(text.encode('utf-8'))
            for file in stage.iterdir():
                if file.is_file():
                    shutil.copyfile(file,output/file.name)
            if result.returncode != 0 or re.search(r'\*ERROR\b',text,re.I) or 'Job finished' not in text:
                raise CalculiXExecutionError(f'PV-E006 Solver failed (exit {result.returncode}). Logs {output}/ccx.log')
        finally:
            shutil.rmtree(stage, ignore_errors=True)
        return self.read_results(job_name,directory=output)

    def read_results(self, job_name: str = 'pipe_pressure', *, directory: Path | None = None) -> CalculiXResult:
        _job_name(job_name)
        directory = directory or self.work_directory
        dat, frd = directory/f'{job_name}.dat', directory/f'{job_name}.frd'
        if not frd.is_file() or frd.stat().st_size == 0:
            raise CalculiXResultError('PV-E007 Missing/empty FRD')
        parsed = parse_calculix_results(dat if dat.is_file() else None,frd,
                                        cylindrical=self.settings.config['model'].get('model_type') == 'solid_pipe')
        if parsed.max_displacement_mm is None or parsed.max_von_mises_stress_MPa is None:
            raise CalculiXResultError('PV-E007 Missing displacement or stress')
        requested = set(self.settings.config.get('analysis', {}).get('requested_outputs', []))
        if 'reaction_force' in requested and not parsed.nodes:
            raise CalculiXResultError('PV-E007 Missing reaction force result')
        if 'reaction_force' in requested and any(node.reaction_force_N is None for node in parsed.nodes):
            raise CalculiXResultError('PV-E007 Missing reaction force result for one or more nodes')
        if parsed.time is None or abs(parsed.time-1.) > 1e-6:
            raise CalculiXResultError('PV-E007 Static step did not reach final time 1')
        pressure = _read_applied_pressure(directory/f'{job_name}.inp')
        if pressure['uniform_MPa'] is None:
            reason = ('Applied pressure unknown for legacy or missing deck.' if pressure['source'] == 'unknown'
                      else 'Nonuniform pressure profile. Uniform cylinder solutions do not apply.')
            check = TheoreticalCheck(None, None, parsed.hoop_stress_MPa, parsed.axial_stress_MPa,
                                     None, None, self.tolerance_percent, False, reason, False)
            reference = dict(method='Lame closed ends', applicable=False, passed=False,
                             tolerance_percent=5., metrics=[], note=reason)
        else:
            effective = copy.deepcopy(self.settings)
            effective.active_load_case()['internal_pressure_MPa'] = pressure['uniform_MPa']
            check = verify_against_thin_wall(effective, parsed.hoop_stress_MPa, parsed.axial_stress_MPa,
                                             tolerance_percent=self.tolerance_percent)
            reference = verify_against_lame(effective, parsed)
        working = float(parsed.max_von_mises_stress_MPa)
        code_check = build_code_check(self.settings, working)
        nodal = directory/f'result_{job_name}.csv'
        with nodal.open('w',encoding='utf-8-sig',newline='') as stream:
            writer = csv.writer(stream)
            writer.writerow(['node_id','x_mm','y_mm','z_mm','ux_mm','uy_mm','uz_mm','sigma_theta_MPa','sigma_theta_status','sigma_z_MPa','sigma_eq_MPa',
                             'sigma_1_MPa','sigma_2_MPa','sigma_3_MPa','RF_x_N','RF_y_N','RF_z_N',
                             'sxx_MPa','syy_MPa','szz_MPa','sxy_MPa','syz_MPa','szx_MPa'])
            for n in parsed.nodes:
                # Keep the legacy numeric column for older readers. Consumers
                # must use the adjacent status field before interpreting it.
                sigma_theta = n.sigma_theta_MPa if n.sigma_theta_MPa is not None else 0.0
                reactions = n.reaction_force_N or (0.0, 0.0, 0.0)
                theta_status = 'available' if n.sigma_theta_MPa is not None else 'not_applicable'
                writer.writerow([n.node_id,*n.coordinates_mm,*n.displacement_mm,sigma_theta,theta_status,
                                 n.sigma_z_MPa,n.sigma_eq_MPa,*n.principal_stress_MPa,*reactions,*n.stress_MPa])
        pvals = [value for node in parsed.nodes for value in node.principal_stress_MPa]
        reaction_nodes = [node for node in parsed.nodes if node.reaction_force_N is not None]
        rvals = [value for node in reaction_nodes for value in node.reaction_force_N]
        principal_extrema = {
            'sigma_1_max_MPa': max((node.principal_stress_MPa[0] for node in parsed.nodes), default=None),
            'sigma_2_max_MPa': max((node.principal_stress_MPa[1] for node in parsed.nodes), default=None),
            'sigma_3_min_MPa': min((node.principal_stress_MPa[2] for node in parsed.nodes), default=None),
            'absolute_max_MPa': max((abs(value) for value in pvals), default=None),
        }
        reaction_summary = {
            'available': bool(reaction_nodes),
            'node_count': len(reaction_nodes),
            'max_resultant_N': max((math.sqrt(sum(value * value for value in node.reaction_force_N))
                                    for node in reaction_nodes), default=0.0),
            'max_component_abs_N': max((abs(value) for value in rvals), default=0.0),
        }
        theta_applicable = bool(parsed.nodes) and all(n.sigma_theta_MPa is not None for n in parsed.nodes)
        return CalculiXResult(job_name,str(directory),str(dat),str(frd),parsed.max_displacement_mm,
                              parsed.max_von_mises_stress_MPa,parsed.hoop_stress_MPa,theta_applicable,
                              parsed.axial_stress_MPa,check,reference,parsed.section,str(nodal),parsed.time,
                              principal_extrema,reaction_summary,code_check,pressure)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description='CalculiX pressure-pipe adapter')
    parser.add_argument('config',nargs='?',default=str(Path(__file__).with_name('analysis_config.json')))
    parser.add_argument('--executable',default=os.environ.get('CCX_EXECUTABLE','ccx'))
    parser.add_argument('--work-directory')
    parser.add_argument('--job-name',default='pipe_pressure')
    parser.add_argument('--tolerance',type=float,default=5.)
    parser.add_argument('--timeout',type=float,default=1800.)
    parser.add_argument('--pressure-result', help='standard 11-column PressureResult CSV from the fluid module')
    parser.add_argument('--pressure-metadata', help='JSON sidecar containing p_ext_MPa and warning flags')
    parser.add_argument('-o','--output',default='calculix_result.json')
    args = parser.parse_args(argv)
    try:
        with CalculiXAdapter.from_file(args.config,executable=args.executable,work_directory=args.work_directory,
                                       tolerance_percent=args.tolerance,timeout_seconds=args.timeout,
                                       pressure_result_csv=args.pressure_result,
                                       pressure_result_metadata=args.pressure_metadata) as adapter:
            result = adapter.run(args.job_name)
            result.save(args.output)
            print(json.dumps(result.to_dict(),ensure_ascii=False,indent=2,allow_nan=False))
        return 0
    except (CalculiXError,CalculiXResultError,OSError,ValueError) as exc:
        code = 'PV-E007' if isinstance(exc,CalculiXResultError) else getattr(exc,'code','PV-E005')
        if 'PV-E004' in str(exc):
            code = 'PV-E004'
        message = str(exc)
        print(message if message.startswith(code) else f'{code} {message}')
        return 2


if __name__ == '__main__':
    raise SystemExit(main())


