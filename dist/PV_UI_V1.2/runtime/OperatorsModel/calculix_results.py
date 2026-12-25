"""CalculiX ASCII FRD datasets and DAT integration-point output.

FRD nodal extrapolated stresses and DAT integration-point stresses remain
separate. Every tensor invariant includes all three shear components.
"""
from __future__ import annotations
import math
import re
from dataclasses import asdict, dataclass
from pathlib import Path


class CalculiXError(RuntimeError):
    """Base class for input, execution and result errors."""
    code = "PV-E006"


class CalculiXResultError(CalculiXError):
    """Requested solver results are missing, malformed or incomplete."""
    code = "PV-E007"


FLOAT = re.compile(r'[-+]?(?:\d+\.?\d*|\.\d+)(?:[EeDd][-+]?\d+)?')


def numbers(text: str) -> list[float]:
    values = [float(v.replace('D', 'E').replace('d', 'e')) for v in FLOAT.findall(text)]
    if not all(map(math.isfinite, values)):
        raise CalculiXResultError('Non-finite numeric result')
    return values


def von_mises(sxx: float, syy: float, szz: float, sxy: float, syz: float, szx: float) -> float:
    return math.sqrt(.5*((sxx-syy)**2+(syy-szz)**2+(szz-sxx)**2)+3*(sxy*sxy+syz*syz+szx*szx))


def principal_stresses(sxx: float, syy: float, szz: float, sxy: float, syz: float, szx: float) -> tuple[float, float, float]:
    """Return the principal stresses of a symmetric 3x3 tensor in descending order.

    A small Jacobi eigensolver keeps the adapter independent of NumPy while being
    stable for the stress tensors emitted by CalculiX.
    """
    a = [[float(sxx), float(sxy), float(szx)],
         [float(sxy), float(syy), float(syz)],
         [float(szx), float(syz), float(szz)]]
    for _ in range(32):
        p, q = 0, 1
        largest = abs(a[0][1])
        for i, j in ((0, 2), (1, 2)):
            if abs(a[i][j]) > largest:
                p, q, largest = i, j, abs(a[i][j])
        if largest <= 1e-12 * max(1.0, max(abs(a[i][i]) for i in range(3))):
            break
        theta = (a[q][q] - a[p][p]) / (2.0 * a[p][q])
        t = math.copysign(1.0 / (abs(theta) + math.sqrt(1.0 + theta * theta)), theta)
        c = 1.0 / math.sqrt(1.0 + t * t)
        s = t * c
        app, aqq, apq = a[p][p], a[q][q], a[p][q]
        a[p][p] = c*c*app - 2.0*s*c*apq + s*s*aqq
        a[q][q] = s*s*app + 2.0*s*c*apq + c*c*aqq
        a[p][q] = a[q][p] = 0.0
        for r in range(3):
            if r in (p, q):
                continue
            arp, arq = a[r][p], a[r][q]
            a[r][p] = a[p][r] = c*arp - s*arq
            a[r][q] = a[q][r] = s*arp + c*arq
    values = sorted((a[0][0], a[1][1], a[2][2]), reverse=True)
    if not all(math.isfinite(v) for v in values):
        raise CalculiXResultError('Non-finite principal stress')
    return values[0], values[1], values[2]


@dataclass(frozen=True)
class NodeResult:
    node_id: int
    coordinates_mm: tuple[float, float, float]
    displacement_mm: tuple[float, float, float]
    # CalculiX FRD order, normalized by component label.
    stress_MPa: tuple[float, float, float, float, float, float]
    sigma_theta_MPa: float | None
    sigma_z_MPa: float
    sigma_eq_MPa: float
    radial_displacement_mm: float | None
    principal_stress_MPa: tuple[float, float, float]
    reaction_force_N: tuple[float, float, float] | None = None


@dataclass(frozen=True)
class ParsedResults:
    max_displacement_mm: float | None
    max_von_mises_stress_MPa: float | None
    hoop_stress_MPa: float | None
    axial_stress_MPa: float | None
    section: dict
    nodes: tuple[NodeResult, ...] = ()
    time: float | None = None


def read_frd(path: Path, *, include_reactions: bool = False):
    """Read ASCII DISP/STRESS at the latest time, rejecting incomplete output.

    Only -1 records inside 2C or recognized -4 datasets are numeric data.
    Component labels govern tensor ordering. A missing latest dataset raises
    instead of silently returning a previous converged increment.
    """
    coordinates, datasets = {}, {}
    mode, name, labels, rows = '', '', [], {}
    header, latest_time, latest_key = None, None, None
    expected = None
    terminated = False
    try:
        for line in path.read_text(encoding='ascii', errors='strict').splitlines():
            if line.strip() == '9999':
                terminated = True
            if line.startswith('    2C'):
                if mode:
                    raise CalculiXResultError('Unterminated FRD block')
                mode, expected = 'coordinates', int(line.split()[1])
                rows = {}
            elif line.startswith('  100C'):
                if mode:
                    raise CalculiXResultError('Unterminated result dataset')
                if not line.startswith('  100CL'):
                    raise CalculiXResultError('Only ASCII long-format FRD is supported')
                parts = line.split()
                # Dataset id, time, node count, format, step, increment.
                if len(parts) < 7:
                    raise CalculiXResultError('Malformed FRD dataset header')
                header = (float(parts[2]), parts[-2], parts[-1])
                latest_time, latest_key, expected = header[0], header, int(parts[3])
                if not math.isfinite(latest_time):
                    raise CalculiXResultError('Invalid dataset time')
            elif line.startswith(' -4'):
                if mode or header is None:
                    raise CalculiXResultError('Invalid dataset start')
                name = line[5:17].strip().split()[0]
                mode, labels, rows = 'dataset', [], {}
            elif line.startswith(' -5') and mode == 'dataset':
                labels.append(line[5:13].strip())
            elif line.startswith(' -1') and (mode == 'coordinates' or (mode == 'dataset' and name in {'DISP','STRESS','FORC'})):
                node = int(line[3:13])
                if node <= 0 or node in rows or '*' in line[13:]:
                    raise CalculiXResultError('Invalid or duplicate node result')
                # 12-character floating-point fields can abut at negative signs.
                data = line[13:]
                if len(data) % 12:
                    raise CalculiXResultError('Malformed fixed-width FRD row')
                values = [float(data[i:i+12].replace('D','E')) for i in range(0, len(data), 12)]
                if not all(map(math.isfinite, values)):
                    raise CalculiXResultError('Non-finite FRD value')
                rows[node] = values
            elif line.startswith(' -2') and mode == 'dataset' and name in {'DISP','STRESS','FORC'}:
                raise CalculiXResultError('Unexpected continuation of a 3/6 component result')
            elif line.startswith(' -3') and mode:
                if mode == 'coordinates':
                    if len(rows) != expected or any(len(v) != 3 for v in rows.values()):
                        raise CalculiXResultError('Incomplete mesh coordinates')
                    coordinates = rows
                elif name in {'DISP','STRESS','FORC'}:
                    required = (['D1','D2','D3'] if name == 'DISP' else
                                ['SXX','SYY','SZZ','SXY','SYZ','SZX'] if name == 'STRESS' else
                                ['F1','F2','F3'])
                    if len(rows) != expected or any(k not in labels for k in required):
                        raise CalculiXResultError('Missing nodes or component labels')
                    indices = [labels.index(k) for k in required]
                    if any(len(v) <= max(indices) for v in rows.values()):
                        raise CalculiXResultError('Missing result components')
                    datasets[(header, name)] = {n: tuple(v[i] for i in indices) for n, v in rows.items()}
                mode = ''
        if mode or not terminated or not coordinates or latest_key is None:
            raise CalculiXResultError('Empty or truncated FRD')
        displacements = datasets.get((latest_key, 'DISP'))
        stresses = datasets.get((latest_key, 'STRESS'))
        if not displacements or not stresses:
            raise CalculiXResultError('Latest increment lacks DISP or STRESS')
        reactions = datasets.get((latest_key, 'FORC'))
        if coordinates.keys() != displacements.keys() or coordinates.keys() != stresses.keys():
            raise CalculiXResultError('Mesh/DISP/STRESS node ids disagree')
        if reactions is not None and coordinates.keys() != reactions.keys():
            raise CalculiXResultError('Mesh/DISP/FORC node ids disagree')
        result = (coordinates, displacements, stresses, latest_time)
        return result + (reactions,) if include_reactions else result
    except (ValueError, IndexError, UnicodeError) as exc:
        raise CalculiXResultError(f'Malformed ASCII FRD {exc}') from exc


def read_dat(path: Path) -> tuple[list[float], list[float]]:
    """Return displacement magnitudes and integration-point von Mises values.

    DAT cannot supply cylindrical stress without integration-point coordinates.
    No hoop or axial stress is guessed from normal-component extrema.
    """
    displacements, invariants = [], []
    mode = ''
    for line in path.read_text(encoding='ascii', errors='strict').splitlines():
        lower = line.lower().strip()
        if lower.startswith('displacements (vx,vy,vz)'):
            mode = 'u'
            displacements = []
        elif lower.startswith('stresses (elem, integ.pnt.,sxx,syy,szz,sxy,sxz,syz)'):
            mode = 's'
            invariants = []
        elif lower and re.match(r'^[+\-\d]', lower):
            vals = numbers(line)
            if mode == 'u' and len(vals) == 4:
                displacements.append(math.sqrt(sum(v*v for v in vals[1:])))
            elif mode == 's' and len(vals) == 8:
                xx, yy, zz, xy, xz, yz = vals[2:]
                invariants.append(von_mises(xx, yy, zz, xy, yz, xz))
            elif mode:
                mode = ''
        elif lower and mode:
            mode = ''
    return displacements, invariants


def parse_calculix_results(dat_path: Path | None, frd_path: Path | None, *, cylindrical: bool = True) -> ParsedResults:
    if frd_path is None:
        if dat_path is None or not dat_path.is_file():
            raise CalculiXResultError('No result files')
        u, vm = read_dat(dat_path)
        return ParsedResults(max(u) if u else None, max(vm) if vm else None, None, None, {})
    coordinates, displacements, stresses, time, reactions = read_frd(frd_path, include_reactions=True)
    nodes = []
    for node in sorted(coordinates):
        x, y, z = coordinates[node]
        ux, uy, uz = displacements[node]
        xx, yy, zz, xy, yz, zx = stresses[node]
        r = math.hypot(x, y)
        hoop = (xx*y*y + yy*x*x - 2*xy*x*y)/(r*r) if r and cylindrical else None
        ur = (ux*x + uy*y)/r if r and cylindrical else None
        nodes.append(NodeResult(node, (x,y,z), (ux,uy,uz), stresses[node], hoop, zz,
                                von_mises(xx,yy,zz,xy,yz,zx), ur,
                                principal_stresses(xx,yy,zz,xy,yz,zx),
                                reactions.get(node) if reactions is not None else None))
    zmin = min(n.coordinates_mm[2] for n in nodes)
    zmax = max(n.coordinates_mm[2] for n in nodes)
    zmid = (zmin+zmax)/2
    sample_z = min({n.coordinates_mm[2] for n in nodes}, key=lambda z: (abs(z-zmid), z))
    middle = [n for n in nodes if abs(n.coordinates_mm[2]-sample_z) < 1e-6]
    radii = [math.hypot(*n.coordinates_mm[:2]) for n in middle]
    ri, ro = min(radii), max(radii)
    tol = max(ro*2e-5, 1e-6)  # FRD coordinates have six significant figures.
    inner = [n for n, r in zip(middle, radii) if abs(r-ri) <= tol]
    outer = [n for n, r in zip(middle, radii) if abs(r-ro) <= tol]
    def mean(rows, field):
        values = [getattr(n,field) for n in rows]
        return sum(values)/len(values) if values and all(v is not None for v in values) else None
    section = dict(sample_z_mm=sample_z, inner_node_count=len(inner), outer_node_count=len(outer),
                   inner_hoop_MPa=mean(inner,'sigma_theta_MPa'), outer_hoop_MPa=mean(outer,'sigma_theta_MPa'),
                   axial_MPa=mean(middle,'sigma_z_MPa'), outer_radial_displacement_mm=mean(outer,'radial_displacement_mm'),
                   inner_von_mises_MPa=mean(inner,'sigma_eq_MPa'))
    return ParsedResults(max(math.sqrt(sum(v*v for v in n.displacement_mm)) for n in nodes),
                         max(n.sigma_eq_MPa for n in nodes), section['inner_hoop_MPa'], section['axial_MPa'],
                         section, tuple(nodes), time)
