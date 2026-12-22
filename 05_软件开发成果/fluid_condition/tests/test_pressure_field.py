import json
import math
import tempfile
import unittest
from pathlib import Path

from fluid.liquid import LiquidLibrary
from fluid.pressure_drop import pressure_drop_from_flow
from fluid.pressure_field import (
    PressureContractError,
    PressureField,
    StubStructuralReceiver,
    load_pressure_field,
    pipe_pressure_field,
    pressure_field_from_dict,
    pressure_field_to_dict,
    save_pressure_field,
)


class TestPressureTransfer(unittest.TestCase):
    """流体 → 结构 压力传递的接口集成测试。"""

    def setUp(self):
        self.water = LiquidLibrary().load_all().get("water")
        self.case = dict(
            liquid=self.water,
            temperature=293.15,
            diameter=0.05,
            length=50.0,
            volumetric_flow=10.0 / 3600.0,
            roughness=0.045e-3,
            local_coefficient=5.0,
        )
        self.drop = pressure_drop_from_flow(**self.case)
        self.p_in = 6.0e5  # 入口表压 0.6 MPa
        self.field = pipe_pressure_field(
            self.drop, self.p_in, case_id="CASE-001", n_points=11
        )

    def test_pressure_field_is_linear_from_inlet_to_outlet(self):
        self.assertEqual(len(self.field.points_m), 11)
        for i, (point, p) in enumerate(zip(self.field.points_m, self.field.pressures_pa)):
            ratio = i / 10.0
            self.assertAlmostEqual(point[0], ratio * 50.0)
            self.assertAlmostEqual(p, self.p_in - ratio * self.drop.total_drop)

    def test_json_round_trip_and_file_round_trip(self):
        data = pressure_field_to_dict(self.field)
        self.assertEqual(data["unit"], "Pa")
        self.assertEqual(data["coordinate_unit"], "m")
        self.assertEqual(pressure_field_from_dict(data), self.field)

        with tempfile.TemporaryDirectory() as tmp:
            path = save_pressure_field(self.field, Path(tmp) / "pressure_field.json")
            self.assertEqual(load_pressure_field(path), self.field)

    def test_structural_stub_receives_correct_summary(self):
        loaded = pressure_field_from_dict(pressure_field_to_dict(self.field))
        summary = StubStructuralReceiver().receive(loaded)

        self.assertEqual(summary.case_id, "CASE-001")
        self.assertEqual(summary.region, "pipe_inner_wall")
        self.assertEqual(summary.point_count, 11)
        self.assertAlmostEqual(summary.p_max_pa, self.p_in)
        self.assertAlmostEqual(summary.p_min_pa, self.p_in - self.drop.total_drop)
        self.assertAlmostEqual(summary.p_mean_pa, self.p_in - self.drop.total_drop / 2)
        self.assertEqual(summary.pressure_type, "gauge")

    def test_receiver_rejects_wrong_version(self):
        bad = PressureField(
            case_id="CASE-001",
            region="pipe_inner_wall",
            points_m=((0.0, 0.0, 0.0),),
            pressures_pa=(1.0e5,),
            version="2.0",
        )
        with self.assertRaises(PressureContractError):
            StubStructuralReceiver().receive(bad)

    def test_receiver_rejects_broken_contract(self):
        broken_fields = [
            PressureField("C", "wall", ((0.0, 0.0, 0.0),), (1.0e5, 2.0e5)),           # 长度不一致
            PressureField("C", "wall", ((0.0, 0.0, 0.0),), (math.nan,)),               # NaN
            PressureField("C", "wall", ((0.0, 0.0),), (1.0e5,)),                       # 坐标不是三维
            PressureField("C", " ", ((0.0, 0.0, 0.0),), (1.0e5,)),                     # 区域为空
            PressureField("C", "wall", ((0.0, 0.0, 0.0),), (1.0e5,), pressure_type="kPa"),
        ]
        receiver = StubStructuralReceiver()
        for field in broken_fields:
            with self.subTest(field=field):
                with self.assertRaises(PressureContractError):
                    receiver.receive(field)

    def test_from_dict_rejects_wrong_unit_and_schema(self):
        data = pressure_field_to_dict(self.field)
        for key, value in (("unit", "kPa"), ("coordinate_unit", "mm"), ("schema", "other")):
            broken = dict(data)
            broken[key] = value
            with self.subTest(key=key):
                with self.assertRaises(PressureContractError):
                    pressure_field_from_dict(broken)

    def test_pipe_field_rejects_bad_inputs(self):
        with self.assertRaises(ValueError):
            pipe_pressure_field(self.drop, self.p_in, case_id="CASE-001", n_points=1)
        with self.assertRaises(ValueError):
            pipe_pressure_field(self.drop, math.nan, case_id="CASE-001")

    def test_absolute_pressure_type_is_preserved(self):
        field = pipe_pressure_field(
            self.drop, 1.0e5 + self.p_in, case_id="CASE-002", pressure_type="absolute"
        )
        data = json.loads(json.dumps(pressure_field_to_dict(field)))
        restored = pressure_field_from_dict(data)
        self.assertEqual(restored.pressure_type, "absolute")
        self.assertEqual(StubStructuralReceiver().receive(restored).pressure_type, "absolute")


if __name__ == "__main__":
    unittest.main()
