"""5 号：流体压力模块（fluid_pressure）。

对外接口：
    from fluid_pressure import solve
    result = solve(case)          # case 可以是 PressureCase 或 dict
    rows = result.to_rows()       # 交给结构侧 setPressureFromFluid(rows)
"""

from .cavitation_check import (
    DEFAULT_REQUIRED_MARGIN_KPA,
    CavitationCheck,
    CavitationResult,
)
from .fluid_library import DATA_DIR, FluidLibrary, FluidProperties
from .pressure_solver import (
    CSV_COLUMNS,
    DEFAULT_P_EXT_KPA,
    ERROR_EXTERNAL_PRESSURE,
    G,
    LOCAL_LOSS_PATH,
    MAX_GAUGE_PRESSURE_MPA,
    MAX_VELOCITY_M_S,
    RE_LAMINAR_MAX,
    RE_TURBULENT_MIN,
    SOURCE_ALIASES,
    SOURCE_LABELS,
    SOURCES,
    Fitting,
    FlowRegime,
    PressureCase,
    PressureResult,
    PressureRow,
    PressureSolver,
    Segment,
    TransitionZoneError,
    blasius_friction_factor,
    classify_regime,
    colebrook_friction_factor,
    csv_filename,
    export_pressure_csv,
    friction_factor,
    load_local_losses,
    solve,
    velocity_from_flow,
)

__all__ = [
    "DATA_DIR",
    "LOCAL_LOSS_PATH",
    "CSV_COLUMNS",
    "DEFAULT_P_EXT_KPA",
    "DEFAULT_REQUIRED_MARGIN_KPA",
    "ERROR_EXTERNAL_PRESSURE",
    "G",
    "MAX_GAUGE_PRESSURE_MPA",
    "MAX_VELOCITY_M_S",
    "RE_LAMINAR_MAX",
    "RE_TURBULENT_MIN",
    "SOURCES",
    "SOURCE_ALIASES",
    "SOURCE_LABELS",
    "CavitationCheck",
    "CavitationResult",
    "Fitting",
    "FlowRegime",
    "FluidLibrary",
    "FluidProperties",
    "PressureCase",
    "PressureResult",
    "PressureRow",
    "PressureSolver",
    "Segment",
    "TransitionZoneError",
    "blasius_friction_factor",
    "classify_regime",
    "colebrook_friction_factor",
    "csv_filename",
    "export_pressure_csv",
    "friction_factor",
    "load_local_losses",
    "solve",
    "velocity_from_flow",
]
