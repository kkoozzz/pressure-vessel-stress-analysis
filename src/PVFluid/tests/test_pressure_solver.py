import json
import math
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from fluid_pressure import (
    CSV_COLUMNS,
    DATA_DIR,
    DEFAULT_P_EXT_KPA,
    ERROR_EXTERNAL_PRESSURE,
    G,
    Fitting,
    FlowRegime,
    PressureCase,
    PressureSolver,
    Segment,
    TransitionZoneError,
    blasius_friction_factor,
    classify_regime,
    colebrook_friction_factor,
    friction_factor,
    solve,
    velocity_from_flow,
)


class StubLoadCase:
    """模拟 2 号材料与工况模块的接收端：setPressureFromFluid(rows)（只读导入）。"""

    REQUIRED_KEYS = {"node", "name", "x_m", "p_g_mpa", "p_abs_mpa", "dp_mpa"}

    def setPressureFromFluid(self, rows: list[dict]) -> "StubLoadCase":
        if not rows:
            raise ValueError("压力边界 rows 不能为空")
        for row in rows:
            missing = self.REQUIRED_KEYS - set(row)
            if missing:
                raise ValueError(f"rows 缺少字段：{sorted(missing)}")
            for key in ("x_m", "p_g_mpa", "p_abs_mpa", "dp_mpa"):
                if not math.isfinite(row[key]):
                    raise ValueError(f"{key} 不是有限数")
        self.rows = list(rows)
        return self


class TestBasicFormulas(unittest.TestCase):
    def test_velocity_from_flow(self):
        expected = (4.0 * (10.0 / 3600.0)) / (math.pi * 0.05 ** 2)
        self.assertAlmostEqual(velocity_from_flow(10.0, 50.0), expected)

    def test_velocity_invalid_inputs(self):
        for q, d in ((0.0, 50.0), (-1.0, 50.0), (10.0, 0.0), (float("nan"), 50.0)):
            with self.subTest(q=q, d=d):
                with self.assertRaises(ValueError):
                    velocity_from_flow(q, d)

    def test_regime_boundaries(self):
        self.assertIs(classify_regime(2299.9), FlowRegime.LAMINAR)
        self.assertIs(classify_regime(2300.0), FlowRegime.TRANSITIONAL)
        self.assertIs(classify_regime(3000.0), FlowRegime.TRANSITIONAL)
        self.assertIs(classify_regime(4000.0), FlowRegime.TRANSITIONAL)
        self.assertIs(classify_regime(4000.1), FlowRegime.TURBULENT)

    def test_blasius_value(self):
        re = 1.0e5
        self.assertAlmostEqual(blasius_friction_factor(re), 0.3164 / re ** 0.25)
        self.assertAlmostEqual(blasius_friction_factor(70467.27), 0.01942, places=4)

    def test_colebrook_residual_is_zero(self):
        re, rel = 1.0e5, 0.001
        f = colebrook_friction_factor(re, rel)
        residual = 1.0 / math.sqrt(f) + 2.0 * math.log10(
            rel / 3.7 + 2.51 / (re * math.sqrt(f))
        )
        self.assertLess(abs(residual), 1e-9)

    def test_friction_factor_selection(self):
        # 光滑管 + Re≤1e5：auto 走 Blasius
        f, model = friction_factor(70467.27, 0.0, FlowRegime.TURBULENT)
        self.assertEqual(model, "Blasius")
        self.assertAlmostEqual(f, blasius_friction_factor(70467.27))
        # 有粗糙度：auto 走 Colebrook
        f2, model2 = friction_factor(70467.27, 0.0009, FlowRegime.TURBULENT)
        self.assertEqual(model2, "Colebrook")
        self.assertAlmostEqual(f2, 0.022694, places=5)
        # 显式指定
        _, m3 = friction_factor(70467.27, 0.0009, FlowRegime.TURBULENT, turbulence_model="blasius")
        self.assertEqual(m3, "Blasius")
        _, m4 = friction_factor(70467.27, 0.0, FlowRegime.TURBULENT, turbulence_model="colebrook")
        self.assertEqual(m4, "Colebrook")
        # 层流
        f5, m5 = friction_factor(1000.0, 0.0, FlowRegime.LAMINAR)
        self.assertAlmostEqual(f5, 0.064)
        self.assertIn("64/Re", m5)

    def test_transition_zone_policy(self):
        with self.assertRaises(TransitionZoneError):
            friction_factor(3000.0, 0.0009, FlowRegime.TRANSITIONAL)
        f_lam, _ = friction_factor(3000.0, 0.0009, FlowRegime.TRANSITIONAL, transition_policy="laminar")
        self.assertAlmostEqual(f_lam, 64.0 / 3000.0)
        f_turb, model = friction_factor(
            3000.0, 0.0009, FlowRegime.TRANSITIONAL, transition_policy="turbulent"
        )
        self.assertAlmostEqual(f_turb, colebrook_friction_factor(3000.0, 0.0009))
        self.assertEqual(model, "Colebrook")

    def test_invalid_model_policy_raise(self):
        with self.assertRaises(ValueError):
            friction_factor(5000.0, 0.0, FlowRegime.TURBULENT, turbulence_model="xxx")
        with self.assertRaises(ValueError):
            friction_factor(5000.0, 0.0, FlowRegime.TURBULENT, transition_policy="xxx")


class TestPressureSolverStandardCase(unittest.TestCase):
    """标准算例：水 20°C、DN50、10 m³/h、50 m、ε=0.045 mm、Σζ=5、泵扬程 H=60 m。"""

    def setUp(self):
        self.result = solve(PressureCase(zeta=5.0))

    def test_flow_and_reynolds(self):
        r = self.result
        self.assertAlmostEqual(r.velocity_m_s, 1.4147106, places=6)
        self.assertAlmostEqual(r.reynolds, 70467.27, delta=0.5)
        self.assertIs(r.regime, FlowRegime.TURBULENT)
        self.assertEqual(r.friction_model, "Colebrook")
        self.assertAlmostEqual(r.friction_factor, 0.02269419, delta=1e-6)

    def test_drop_breakdown_and_hand_calculation_within_2pct(self):
        r = self.result
        q_pa = 0.5 * r.density_kg_m3 * r.velocity_m_s ** 2
        self.assertAlmostEqual(r.dynamic_pressure_mpa, q_pa / 1e6, places=12)
        self.assertAlmostEqual(r.friction_drop_mpa, r.friction_factor * (50 / 0.05) * q_pa / 1e6, places=12)
        self.assertAlmostEqual(r.local_drop_mpa, 5.0 * q_pa / 1e6, places=12)
        self.assertAlmostEqual(r.total_drop_mpa, r.friction_drop_mpa + r.local_drop_mpa, places=12)

        # 手算校验（用显式近似式算 f，与 Colebrook 解对比，要求相对误差 ≤2%）
        rel_rough = 0.045 / 50.0
        f_hand = 0.25 / math.log10(rel_rough / 3.7 + 5.74 / r.reynolds ** 0.9) ** 2
        total_hand = (f_hand * (50 / 0.05) * q_pa + 5.0 * q_pa) / 1e6
        rel_error = abs(r.total_drop_mpa - total_hand) / total_hand
        self.assertLessEqual(rel_error, 0.02)

    def test_boundary_pressure_matches_rho_g_H_within_1pct(self):
        r = self.result
        p_in_hand = r.density_kg_m3 * 9.80665 * 60.0 / 1e6
        rel_error = abs(r.inlet_p_g_mpa - p_in_hand) / p_in_hand
        self.assertLessEqual(rel_error, 0.01)
        self.assertAlmostEqual(r.outlet_p_g_mpa, r.inlet_p_g_mpa - r.total_drop_mpa, places=12)

    def test_pressure_profile_monotonic_and_endpoints_consistent(self):
        r = self.result
        rows = r.rows
        self.assertEqual(len(rows), 11)
        self.assertEqual([round(row.x_m, 6) for row in rows], [5.0 * i for i in range(11)])
        pressures = [row.p_g_mpa for row in rows]
        self.assertTrue(all(b < a for a, b in zip(pressures, pressures[1:])), "压力应沿程单调下降")
        self.assertAlmostEqual(rows[0].p_g_mpa, r.inlet_p_g_mpa, places=12)
        self.assertAlmostEqual(rows[-1].p_g_mpa, r.outlet_p_g_mpa, places=12)
        self.assertAlmostEqual(rows[0].p_g_mpa - rows[-1].p_g_mpa, r.total_drop_mpa, places=12)

    def test_abs_and_net_pressure_relations(self):
        r = self.result
        p_ext_mpa = r.p_ext_kpa / 1000.0
        self.assertAlmostEqual(r.p_ext_kpa, DEFAULT_P_EXT_KPA)
        for row in r.rows:
            self.assertAlmostEqual(row.p_abs_mpa, row.p_g_mpa + p_ext_mpa, places=12)
            self.assertAlmostEqual(row.dp_mpa, row.p_abs_mpa - p_ext_mpa, places=12)
        self.assertAlmostEqual(r.inlet_p_abs_mpa, r.inlet_p_g_mpa + p_ext_mpa, places=12)
        self.assertAlmostEqual(r.outlet_dp_mpa, r.outlet_p_g_mpa, places=12)
        self.assertEqual(r.external_pressure_nodes, ())
        self.assertEqual(r.error_codes, ())

    def test_default_case_values(self):
        r = self.result
        self.assertAlmostEqual(r.total_drop_mpa, 0.027663773, delta=1e-7)
        self.assertAlmostEqual(r.outlet_p_g_mpa, 0.559676108, delta=1e-7)
        self.assertAlmostEqual(r.outlet_p_abs_mpa, 0.661001108, delta=1e-7)
        self.assertTrue(r.cavitation.passed)


class TestPressureSources(unittest.TestCase):
    def test_tank_head(self):
        r = solve(PressureCase(source="tank_head", tank_head_m=30.0, zeta=5.0, pump_head_m=None))
        p_in_hand = r.density_kg_m3 * 9.80665 * 30.0 / 1e6
        rel_error = abs(r.inlet_p_g_mpa - p_in_hand) / p_in_hand
        self.assertLessEqual(rel_error, 0.01)
        self.assertAlmostEqual(r.outlet_p_g_mpa, r.inlet_p_g_mpa - r.total_drop_mpa, places=12)

    def test_inlet_pressure(self):
        r = solve(PressureCase(source="inlet_pressure", inlet_pressure_mpa=0.6, zeta=5.0))
        self.assertAlmostEqual(r.inlet_p_g_mpa, 0.6)
        self.assertAlmostEqual(r.outlet_p_g_mpa, 0.6 - r.total_drop_mpa, places=12)

    def test_outlet_to_ambient(self):
        r = solve(PressureCase(source="outlet_to_ambient", zeta=5.0))
        self.assertEqual(r.source, "outlet_to_ambient")
        self.assertAlmostEqual(r.outlet_p_g_mpa, 0.0, places=12)
        self.assertAlmostEqual(r.inlet_p_g_mpa, r.total_drop_mpa, places=12)
        self.assertAlmostEqual(r.outlet_p_abs_mpa, r.p_ext_kpa / 1000.0, places=12)
        # 出口 dp=0，按数据字典触发 PV-E010
        self.assertIn(ERROR_EXTERNAL_PRESSURE, r.error_codes)
        self.assertEqual(r.external_pressure_nodes, (10,))

    def test_legacy_outlet_ambient_alias_maps_to_canonical_name(self):
        r = solve(PressureCase(source="outlet_ambient", zeta=5.0))
        self.assertEqual(r.source, "outlet_to_ambient")
        self.assertAlmostEqual(r.outlet_p_g_mpa, 0.0, places=12)

    def test_missing_source_parameter_raises(self):
        with self.assertRaises(ValueError):
            solve(PressureCase(source="pump_head", pump_head_m=None))
        with self.assertRaises(ValueError):
            solve(PressureCase(source="tank_head", tank_head_m=None))
        with self.assertRaises(ValueError):
            solve(PressureCase(source="inlet_pressure", inlet_pressure_mpa=None))
        with self.assertRaises(ValueError):
            solve(PressureCase(source="unknown"))


    def test_seawater_and_crude_oil_solve(self):
        sea = solve(PressureCase(liquid_id="seawater", temperature_c=20.0, zeta=2.0))
        self.assertAlmostEqual(sea.density_kg_m3, 1024.9, places=6)
        self.assertAlmostEqual(sea.viscosity_pa_s, 0.001077, places=9)
        self.assertAlmostEqual(sea.vapor_pressure_kpa, 2.291, places=6)
        self.assertIs(sea.regime, FlowRegime.TURBULENT)

        crude = solve(PressureCase(liquid_id="crude_oil", temperature_c=20.0, zeta=2.0))
        self.assertAlmostEqual(crude.density_kg_m3, 860.0, places=6)
        self.assertAlmostEqual(crude.viscosity_pa_s, 0.010, places=9)
        self.assertIs(crude.regime, FlowRegime.TURBULENT)

        # 温度超出介质数据范围时拒绝（不做外推）
        with self.assertRaises(ValueError):
            solve(PressureCase(liquid_id="crude_oil", temperature_c=5.0))
        with self.assertRaises(ValueError):
            solve(PressureCase(liquid_id="seawater", temperature_c=80.0))

class TestExternalPressureAndPExt(unittest.TestCase):
    def test_pump_head_too_low_triggers_PV_E010(self):
        r = solve(PressureCase(source="pump_head", pump_head_m=1.0, zeta=5.0))
        self.assertLess(r.outlet_p_g_mpa, 0.0)
        self.assertIn(ERROR_EXTERNAL_PRESSURE, r.error_codes)
        self.assertGreater(len(r.external_pressure_nodes), 0)
        self.assertEqual(
            r.external_pressure_nodes,
            tuple(row.node for row in r.rows if row.dp_mpa <= 0.0),
        )
        self.assertTrue(any(ERROR_EXTERNAL_PRESSURE in w for w in r.warnings))

    def test_p_ext_default_and_change(self):
        base = solve(PressureCase(zeta=5.0))  # p_ext = 101.325 kPa
        changed = solve(PressureCase(zeta=5.0, p_ext_kpa=90.0))
        self.assertAlmostEqual(base.p_ext_kpa, 101.325)
        shift_mpa = (101.325 - 90.0) / 1000.0
        # 表压、净压与 p_ext 无关；绝压随 p_ext 等量平移
        self.assertAlmostEqual(changed.outlet_p_g_mpa, base.outlet_p_g_mpa, places=12)
        self.assertAlmostEqual(changed.outlet_dp_mpa, base.outlet_dp_mpa, places=12)
        self.assertAlmostEqual(base.outlet_p_abs_mpa - changed.outlet_p_abs_mpa, shift_mpa, places=9)
        self.assertAlmostEqual(base.inlet_p_abs_mpa - changed.inlet_p_abs_mpa, shift_mpa, places=9)
        rel_error = abs((base.outlet_p_abs_mpa - changed.outlet_p_abs_mpa) - shift_mpa) / shift_mpa
        self.assertLessEqual(rel_error, 0.001)

    def test_p_ext_out_of_range_raises(self):
        for p_ext in (-0.1, 10000.1, float("nan")):
            with self.subTest(p_ext=p_ext):
                with self.assertRaises(ValueError):
                    solve(PressureCase(zeta=5.0, p_ext_kpa=p_ext))


class TestSegmentsAndLocalLosses(unittest.TestCase):
    def test_segments_advance(self):
        r = solve(
            PressureCase(
                zeta=0.0,
                segments=(
                    Segment(name="直管段", length_m=20.0, zeta=0.5, z_m=2.0),
                    Segment(name="弯头阀段", length_m=30.0, zeta=1.5, z_m=5.0),
                ),
            )
        )
        self.assertEqual(r.length_m, 50.0)
        self.assertEqual(r.local_coefficient, 2.0)
        self.assertEqual(len(r.rows), 3)
        self.assertEqual([row.name for row in r.rows], ["入口", "直管段", "弯头阀段"])
        self.assertEqual([row.x_m for row in r.rows], [0.0, 20.0, 50.0])
        self.assertEqual([row.seg for row in r.rows], [0, 1, 2])
        self.assertEqual([row.z_m for row in r.rows], [0.0, 2.0, 5.0])

        q_pa = 0.5 * r.density_kg_m3 * r.velocity_m_s ** 2
        f = r.friction_factor
        dpf1, dpm1 = f * (20.0 / 0.05) * q_pa, 0.5 * q_pa
        dpf2, dpm2 = f * (30.0 / 0.05) * q_pa, 1.5 * q_pa
        drop1 = (dpf1 + dpm1) / 1e6
        drop2 = (dpf2 + dpm2) / 1e6
        # v2.2 起各段 z_m 参与位差项：相邻节点压差 = 本段沿程+局部 + ρg(段末 z − 段初 z)
        lift1 = r.density_kg_m3 * G * 2.0 / 1e6
        lift2 = r.density_kg_m3 * G * 3.0 / 1e6
        self.assertAlmostEqual(r.rows[1].dpf_pa, dpf1, places=9)
        self.assertAlmostEqual(r.rows[1].dpm_pa, dpm1, places=9)
        self.assertAlmostEqual(r.rows[2].dpf_pa, dpf2, places=9)
        self.assertAlmostEqual(r.rows[2].dpm_pa, dpm2, places=9)
        self.assertEqual(r.rows[0].dpf_pa, 0.0)
        self.assertEqual(r.rows[0].dpm_pa, 0.0)
        self.assertAlmostEqual(r.rows[0].p_g_mpa - r.rows[1].p_g_mpa, drop1 + lift1, places=10)
        self.assertAlmostEqual(r.rows[1].p_g_mpa - r.rows[2].p_g_mpa, drop2 + lift2, places=10)
        self.assertAlmostEqual(r.total_drop_mpa, drop1 + drop2, places=12)
        self.assertAlmostEqual(r.elevation_delta_m, 5.0, places=12)
        self.assertAlmostEqual(r.elevation_drop_mpa, lift1 + lift2, places=12)
        self.assertAlmostEqual(r.local_drop_mpa, 2.0 * q_pa / 1e6, places=12)
        self.assertAlmostEqual(sum(row.dpf_pa for row in r.rows), r.friction_drop_mpa * 1e6, places=6)
        self.assertAlmostEqual(sum(row.dpm_pa for row in r.rows), r.local_drop_mpa * 1e6, places=6)

    def test_fittings_library_defaults_and_override(self):
        r = solve(
            PressureCase(
                fittings=(Fitting("elbow_90", count=2), Fitting("valve_gate", count=1)),
                zeta=0.0,
            )
        )
        self.assertAlmostEqual(r.local_coefficient, 2 * 0.9 + 0.2)  # 2.0

        r2 = solve(
            PressureCase(
                fittings=(Fitting("elbow_90", count=2, zeta=1.1), Fitting("valve_gate", count=1)),
                zeta=0.5,
            )
        )
        self.assertAlmostEqual(r2.local_coefficient, 2 * 1.1 + 0.2 + 0.5)  # 2.9

    def test_zeta_validation(self):
        for case in (
            PressureCase(zeta=-0.1),
            PressureCase(zeta=10.1),
            PressureCase(fittings=(Fitting("valve_check", count=6),)),  # 2.0*6=12 > 10
            PressureCase(fittings=(Fitting("no_such_fitting"),)),
            PressureCase(fittings=(Fitting("elbow_90", count=0),)),
            PressureCase(fittings=(Fitting("elbow_90", zeta=-1.0),)),
            PressureCase(segments=(Segment("a", 10.0, zeta=11.0),)),
            PressureCase(segments=(Segment("a", 10.0, zeta=6.0), Segment("b", 10.0, zeta=5.0))),
            PressureCase(segments=(Segment("a", 0.0),)),
            PressureCase(zeta=1.0, segments=(Segment("a", 10.0, zeta=1.0),)),
        ):
            with self.subTest(case=case):
                with self.assertRaises(ValueError):
                    solve(case)


class TestElevationHead(unittest.TestCase):
    """v2.2：出口相对入口高差 elevation_delta_m / 分段标高 z_m 参与位差项 ρgΔz。"""

    def test_pump_head_with_rising_elevation(self):
        base = solve(PressureCase(zeta=2.0, pump_head_m=60.0))
        lift = solve(PressureCase(zeta=2.0, pump_head_m=60.0, elevation_delta_m=10.0))
        static_mpa = base.density_kg_m3 * G * 10.0 / 1e6  # 水 20 ℃ 约 0.0979 MPa
        self.assertAlmostEqual(lift.elevation_drop_mpa, static_mpa, places=12)
        self.assertAlmostEqual(lift.elevation_delta_m, 10.0, places=12)
        # 入口压力只由泵扬程决定（不变）；出口多扣一个 ρgΔz
        self.assertAlmostEqual(lift.inlet_p_g_mpa, base.inlet_p_g_mpa, places=12)
        self.assertAlmostEqual(lift.total_drop_mpa, base.total_drop_mpa, places=12)
        self.assertAlmostEqual(lift.outlet_p_g_mpa, base.outlet_p_g_mpa - static_mpa, places=12)
        self.assertAlmostEqual(
            lift.outlet_p_g_mpa,
            lift.inlet_p_g_mpa - lift.total_drop_mpa - lift.elevation_drop_mpa,
            places=12,
        )
        # 标高与压力沿管长同步线性分布：z 从 0 升到 Δz，压力逐点扣 static_mpa·x/L
        self.assertEqual(lift.rows[0].z_m, 0.0)
        self.assertAlmostEqual(lift.rows[-1].z_m, 10.0, places=12)
        for row_b, row_l in zip(base.rows, lift.rows):
            frac = row_l.x_m / lift.length_m
            self.assertAlmostEqual(row_l.z_m, 10.0 * frac, places=12)
            self.assertAlmostEqual(row_l.p_g_mpa, row_b.p_g_mpa - static_mpa * frac, places=12)

    def test_outlet_to_ambient_elevation_reversed_to_inlet(self):
        r = solve(PressureCase(zeta=2.0, source="outlet_to_ambient", elevation_delta_m=15.0))
        self.assertAlmostEqual(r.outlet_p_g_mpa, 0.0, places=12)
        static_mpa = r.density_kg_m3 * G * 15.0 / 1e6
        self.assertAlmostEqual(r.inlet_p_g_mpa, r.total_drop_mpa + static_mpa, places=12)

    def test_downhill_elevation_raises_pressure(self):
        up = solve(PressureCase(zeta=2.0, elevation_delta_m=10.0))
        down = solve(PressureCase(zeta=2.0, elevation_delta_m=-10.0))
        static_mpa = up.density_kg_m3 * G * 10.0 / 1e6
        self.assertAlmostEqual(down.elevation_drop_mpa, -static_mpa, places=12)
        self.assertAlmostEqual(
            down.outlet_p_g_mpa, up.outlet_p_g_mpa + 2.0 * static_mpa, places=12
        )

    def test_segments_z_m_equals_linear_elevation_delta(self):
        via_segments = solve(
            PressureCase(
                zeta=0.0,
                segments=(
                    Segment("上段", 25.0, zeta=1.0, z_m=5.0),
                    Segment("下段", 25.0, zeta=1.0, z_m=10.0),
                ),
            )
        )
        via_delta = solve(PressureCase(zeta=2.0, elevation_delta_m=10.0, n_points=3))
        self.assertAlmostEqual(
            via_segments.inlet_p_g_mpa, via_delta.inlet_p_g_mpa, places=12
        )
        self.assertAlmostEqual(
            via_segments.outlet_p_g_mpa, via_delta.outlet_p_g_mpa, places=12
        )
        self.assertAlmostEqual(
            via_segments.elevation_drop_mpa, via_delta.elevation_drop_mpa, places=12
        )
        self.assertAlmostEqual(via_segments.elevation_delta_m, 10.0, places=12)
        # 逐段 z 可以非均匀：下坡段压力回升
        mixed = solve(
            PressureCase(
                zeta=0.0,
                segments=(
                    Segment("爬升", 25.0, zeta=0.0, z_m=8.0),
                    Segment("回落", 25.0, zeta=0.0, z_m=2.0),
                ),
            )
        )
        drop_first = mixed.rows[0].p_g_mpa - mixed.rows[1].p_g_mpa
        drop_second = mixed.rows[1].p_g_mpa - mixed.rows[2].p_g_mpa
        # 压降差 = ρg(8−0) − ρg(2−8) = 14ρg（沿程项两段相同，相减抵消）
        self.assertAlmostEqual(drop_first - drop_second, 14.0 * mixed.density_kg_m3 * G / 1e6, places=10)
        self.assertAlmostEqual(mixed.elevation_delta_m, 2.0, places=12)

    def test_segments_and_elevation_are_mutually_exclusive(self):
        with self.assertRaises(ValueError):
            solve(
                PressureCase(
                    segments=(Segment("a", 50.0, zeta=2.0, z_m=3.0),),
                    elevation_delta_m=3.0,
                )
            )

    def test_large_rise_triggers_external_pressure_and_cavitation(self):
        r = solve(PressureCase(zeta=0.0, pump_head_m=2.0, elevation_delta_m=40.0))
        self.assertLess(r.outlet_p_g_mpa, 0.0)
        self.assertIn(ERROR_EXTERNAL_PRESSURE, r.error_codes)
        self.assertFalse(r.cavitation.passed)

    def test_bridge_passes_delta_z_through(self):
        import subprocess

        root = Path(__file__).resolve().parent.parent
        payload = {
            "liquid_id": "water",
            "temperature_c": 20.0,
            "diameter_mm": 50.0,
            "length_m": 50.0,
            "flow_m3_h": 10.0,
            "roughness_mm": 0.045,
            "source": "pump_head",
            "pump_head_m": 60.0,
            "zeta": 2.0,
            "delta_z_m": 10.0,
        }
        proc = subprocess.run(
            [sys.executable, str(root / "pvfluid_bridge.py")],
            input=json.dumps(payload).encode("utf-8"),
            capture_output=True,
            check=True,
            timeout=30,
        )
        out = json.loads(proc.stdout.decode("utf-8"))
        self.assertTrue(out["ok"])
        self.assertAlmostEqual(out["result"]["elevation_delta_m"], 10.0, places=12)
        direct = solve(PressureCase(zeta=2.0, pump_head_m=60.0, elevation_delta_m=10.0))
        self.assertAlmostEqual(
            out["result"]["outlet_p_g_mpa"], direct.outlet_p_g_mpa, places=12
        )


class TestBridgeContract(unittest.TestCase):
    """pvfluid_bridge.py 与界面/外部脚本的 JSON 契约（规范来源名、默认单弯管基准）。"""

    @staticmethod
    def _run_bridge(payload: dict) -> dict:
        import subprocess

        root = Path(__file__).resolve().parent.parent
        proc = subprocess.run(
            [sys.executable, str(root / "pvfluid_bridge.py")],
            input=json.dumps(payload).encode("utf-8"),
            capture_output=True,
            timeout=30,
        )
        return json.loads(proc.stdout.decode("utf-8"))

    @staticmethod
    def _default_bend_payload(q_m3_h: float, source: str = "outlet_to_ambient") -> dict:
        # 默认 90° 单弯管：DN500（D488）、L=5 m、水 20 ℃、ε=0.045 mm、1 弯头 ζ=0.168 + 进出口 1.5
        return {
            "liquid_id": "water",
            "temperature_c": 20.0,
            "diameter_mm": 488.0,
            "length_m": 5.0,
            "flow_m3_h": q_m3_h,
            "roughness_mm": 0.045,
            "source": source,
            "zeta": 0.168 + 1.5,
            "delta_z_m": 0.0,
        }

    def test_canonical_outlet_to_ambient_default_bend(self):
        out = self._run_bridge(self._default_bend_payload(3000.0))
        self.assertTrue(out["ok"], out.get("error"))
        r = out["result"]
        self.assertEqual(r["source"], "outlet_to_ambient")
        self.assertAlmostEqual(r["total_drop_mpa"] * 1000.0, 17.8056, places=2)
        self.assertAlmostEqual(r["friction_drop_mpa"] * 1000.0, 1.280, places=2)
        self.assertAlmostEqual(r["local_drop_mpa"] * 1000.0, 16.526, places=2)
        self.assertAlmostEqual(r["inlet_p_g_mpa"], r["total_drop_mpa"], places=12)
        self.assertAlmostEqual(r["outlet_p_g_mpa"], 0.0, places=12)
        self.assertAlmostEqual(r["velocity_m_s"], 4.4554, places=3)

    def test_legacy_alias_and_canonical_name_equivalent(self):
        canonical = self._run_bridge(self._default_bend_payload(3000.0, "outlet_to_ambient"))
        legacy = self._run_bridge(self._default_bend_payload(3000.0, "outlet_ambient"))
        self.assertTrue(canonical["ok"] and legacy["ok"])
        self.assertAlmostEqual(
            canonical["result"]["total_drop_mpa"],
            legacy["result"]["total_drop_mpa"],
            places=12,
        )

    def test_q2000_and_quadratic_scaling(self):
        low = self._run_bridge(self._default_bend_payload(2000.0))
        high = self._run_bridge(self._default_bend_payload(3000.0))
        self.assertTrue(low["ok"] and high["ok"])
        self.assertAlmostEqual(low["result"]["total_drop_mpa"] * 1000.0, 7.9285, places=2)
        ratio = high["result"]["total_drop_mpa"] / low["result"]["total_drop_mpa"]
        self.assertAlmostEqual(ratio, 2.2458, places=3)
        self.assertGreater(ratio, 2.2)
        self.assertLess(ratio, 2.3)

    def test_unknown_source_reports_clear_error(self):
        out = self._run_bridge(self._default_bend_payload(3000.0, "unknown_source"))
        self.assertFalse(out["ok"])
        self.assertIn("未知压力来源", out["error"])
        self.assertNotIn("TypeError", out["error"])


class TestValidationAndInterface(unittest.TestCase):
    def test_invalid_inputs(self):
        bad_cases = [
            PressureCase(flow_m3_h=0.0),
            PressureCase(flow_m3_h=-5.0),
            PressureCase(diameter_mm=0.0),
            PressureCase(length_m=0.0),
            PressureCase(roughness_mm=-0.01),
            PressureCase(roughness_mm=60.0),
            PressureCase(diameter_mm=10.0, flow_m3_h=10.0),   # v≈35.4 m/s > 5
            PressureCase(source="inlet_pressure", inlet_pressure_mpa=-0.1),
            PressureCase(source="inlet_pressure", inlet_pressure_mpa=45.0),  # p_g > 40 MPa
            PressureCase(source="pump_head", pump_head_m=0.0),
            PressureCase(source="tank_head", tank_head_m=-1.0),
            PressureCase(n_points=1),
            PressureCase(turbulence_model="foo"),
            PressureCase(transition_policy="foo"),
            PressureCase(temperature_c=200.0),                # 水超出 10~60 °C
            PressureCase(liquid_id="unobtainium"),
        ]
        for case in bad_cases:
            with self.subTest(case=case):
                with self.assertRaises((ValueError, KeyError)):
                    solve(case)

    def test_transition_zone_in_solver(self):
        # 水 20 °C、DN50 时 Re≈3000 对应 Q≈0.4257 m³/h
        with self.assertRaises(TransitionZoneError):
            solve(PressureCase(flow_m3_h=0.4257, zeta=5.0))
        r = solve(PressureCase(flow_m3_h=0.4257, zeta=5.0, transition_policy="laminar"))
        self.assertIs(r.regime, FlowRegime.TRANSITIONAL)
        self.assertAlmostEqual(r.friction_factor, 64.0 / r.reynolds)

    def test_laminar_case(self):
        r = solve(PressureCase(flow_m3_h=0.3, zeta=0.0))
        self.assertIs(r.regime, FlowRegime.LAMINAR)
        self.assertEqual(r.friction_model, "层流 64/Re")
        self.assertAlmostEqual(r.friction_factor, 64.0 / r.reynolds)
        self.assertEqual(r.local_drop_mpa, 0.0)

    def test_blasius_smooth_pipe(self):
        r = solve(PressureCase(roughness_mm=0.0, zeta=0.0))
        self.assertEqual(r.friction_model, "Blasius")
        self.assertAlmostEqual(r.friction_factor, blasius_friction_factor(r.reynolds))

    def test_dict_case_and_unknown_keys(self):
        r1 = solve(PressureCase(zeta=5.0))
        r2 = solve(
            {
                "liquid_id": "water",
                "temperature_c": 20.0,
                "diameter_mm": 50.0,
                "length_m": 50.0,
                "flow_m3_h": 10.0,
                "roughness_mm": 0.045,
                "source": "pump_head",
                "pump_head_m": 60.0,
                "p_ext_kpa": 101.325,
                "zeta": 5.0,
            }
        )
        self.assertAlmostEqual(r1.total_drop_mpa, r2.total_drop_mpa, places=12)
        self.assertAlmostEqual(r1.inlet_p_g_mpa, r2.inlet_p_g_mpa, places=12)
        with self.assertRaises(TypeError):
            solve({"liquid_id": "water", "unknown_field": 1})

    def test_interface_rows_for_structure_module(self):
        r = solve(PressureCase(zeta=5.0))
        rows = r.to_rows()
        self.assertEqual(len(rows), 11)
        self.assertEqual(
            set(rows[0]),
            {"node", "name", "x_m", "p_g_mpa", "p_abs_mpa", "dp_mpa"},
        )
        stub = StubLoadCase().setPressureFromFluid(rows)
        self.assertEqual(len(stub.rows), 11)
        self.assertTrue(all(row["dp_mpa"] > 0 for row in stub.rows))

    def test_result_export_json(self):
        r = solve(PressureCase(zeta=5.0))
        data = r.to_dict()
        self.assertEqual(data["schema"], "fluid_pressure.result")
        self.assertEqual(data["version"], "2.2.0")
        self.assertEqual(data["elevation_delta_m"], 0.0)
        self.assertEqual(data["elevation_drop_mpa"], 0.0)
        self.assertEqual(data["regime"], "湍流")
        text = json.dumps(data, ensure_ascii=False)
        self.assertIn("cavitation", json.loads(text))
        self.assertIn("segment_rows", json.loads(text))
        self.assertEqual(len(data["segment_rows"]), 11)
        self.assertEqual(set(data["segment_rows"][0]), set(CSV_COLUMNS))
        with tempfile.TemporaryDirectory() as tmp:
            path = r.save_json(Path(tmp) / "pressure_result.json")
            self.assertTrue(path.exists())
            loaded = json.loads(path.read_text(encoding="utf-8"))
            self.assertEqual(loaded["case_id"], r.case_id)
            self.assertEqual(len(loaded["rows"]), 11)

    def test_non_finite_inputs_rejected_for_every_numeric_field(self):
        nan, inf = float("nan"), float("inf")
        bad_overrides = [
            {"temperature_c": nan},
            {"diameter_mm": inf},
            {"length_m": nan},
            {"flow_m3_h": inf},
            {"roughness_mm": nan},
            {"p_ext_kpa": inf},
            {"zeta": nan},
            {"pump_head_m": nan},
            {"z_m": inf},
            {"elevation_delta_m": nan},
            {"elevation_delta_m": inf},
            {"source": "tank_head", "pump_head_m": None, "tank_head_m": inf},
            {"source": "inlet_pressure", "inlet_pressure_mpa": nan},
            {"segments": (Segment("a", nan),)},
            {"segments": (Segment("a", 10.0, zeta=nan),)},
            {"segments": (Segment("a", 10.0, z_m=inf),)},
            {"fittings": (Fitting("elbow_90", zeta=nan),)},
            {"n_points": float("nan")},
        ]
        for overrides in bad_overrides:
            with self.subTest(overrides=overrides):
                with self.assertRaises((ValueError, TypeError)):
                    solve(PressureCase(**overrides))

    def test_missing_liquid_data_file_rejected(self):
        from fluid_pressure import FluidLibrary

        with tempfile.TemporaryDirectory() as tmp:
            library = FluidLibrary(data_dir=tmp).load_all()
            self.assertEqual(library.names(), [])
            with self.assertRaises(KeyError):
                solve(PressureCase(liquid_id="water"), library=library)
            # 只放了部分介质、缺 water 数据文件时同样拒绝
            src = Path(DATA_DIR) / "diesel_0.json"
            (Path(tmp) / src.name).write_text(src.read_text(encoding="utf-8"), encoding="utf-8")
            library2 = FluidLibrary(data_dir=tmp).load_all()
            self.assertEqual(library2.names(), ["diesel_0"])
            with self.assertRaises(KeyError):
                solve(PressureCase(liquid_id="water"), library=library2)

    def test_solver_instance_reusable(self):
        solver = PressureSolver()
        a = solver.solve(PressureCase(zeta=5.0))
        b = solver.solve(PressureCase(zeta=0.0))
        self.assertGreater(a.total_drop_mpa, b.total_drop_mpa)
        self.assertAlmostEqual(a.total_drop_mpa - b.total_drop_mpa, 5.0 * a.dynamic_pressure_mpa, places=10)


if __name__ == "__main__":
    unittest.main()
