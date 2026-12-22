import json
import tempfile
import unittest
from pathlib import Path
import sys

MODULE = Path(__file__).resolve().parents[2] / "SourceCode" / "OperatorsModel"
sys.path.insert(0, str(MODULE))

from parameter_settings import ParameterSettings, ParameterValidationError, validate_config


ROOT = MODULE
CONFIG = ROOT / "analysis_config.json"


class ParameterSettingsTests(unittest.TestCase):
    def setUp(self):
        self.settings = ParameterSettings.from_file(CONFIG)

    def test_valid_configuration(self):
        self.assertEqual(self.settings.config["project"]["project_id"], "PIPE-001")

    def test_inner_diameter(self):
        self.assertAlmostEqual(self.settings.derived_values()["inner_diameter_mm"], 90.0)

    def test_cross_section_area(self):
        self.assertAlmostEqual(self.settings.derived_values()["cross_section_area_mm2"], 1492.2565, places=3)

    def test_hoop_stress(self):
        self.assertAlmostEqual(self.settings.derived_values()["hoop_stress_MPa"], 20.0)

    def test_longitudinal_stress(self):
        self.assertAlmostEqual(self.settings.derived_values()["longitudinal_stress_MPa"], 10.0)

    def test_safety_factor(self):
        self.assertAlmostEqual(self.settings.derived_values()["safety_factor"], 156.7 / 20.0)

    def test_set_model(self):
        self.settings.set_model(outer_diameter_mm=120, wall_thickness_mm=6, length_mm=1500)
        self.assertEqual(self.settings.config["model"]["outer_diameter_mm"], 120)

    def test_set_material(self):
        self.settings.set_material(name="Q355", elastic_modulus_MPa=206000, poisson_ratio=0.29, yield_strength_MPa=355, allowable_stress_MPa=236)
        self.assertEqual(self.settings.config["material"]["name"], "Q355")

    def test_set_analysis(self):
        self.settings.set_analysis(analysis_type="static_linear", large_deformation=False, nonlinear=False, solver_name="FastCAE", requested_outputs=["displacement"])
        self.assertEqual(self.settings.config["analysis"]["solver_name"], "FastCAE")

    def test_active_case(self):
        self.assertEqual(self.settings.active_load_case()["case_id"], "LC-001")

    def test_fastcae_payload(self):
        payload = self.settings.fastcae_payload()
        self.assertEqual(payload["format"], "FastCAE-parameter-payload")
        self.assertEqual(payload["model"]["sets"]["pressure"], "inner_wall")

    def test_save_and_reload(self):
        with tempfile.TemporaryDirectory() as directory:
            target = Path(directory) / "saved.json"
            self.settings.save(target)
            reloaded = ParameterSettings.from_file(target)
            self.assertEqual(reloaded.config, self.settings.config)

    def test_missing_material_is_rejected(self):
        config = json.loads(CONFIG.read_text(encoding="utf-8"))
        del config["material"]
        with self.assertRaises(ParameterValidationError):
            ParameterSettings(config)

    def test_negative_pressure_is_rejected(self):
        config = json.loads(CONFIG.read_text(encoding="utf-8"))
        config["load_cases"][0]["internal_pressure_MPa"] = -1
        with self.assertRaises(ParameterValidationError):
            ParameterSettings(config)

    def test_excessive_wall_thickness_is_rejected(self):
        config = json.loads(CONFIG.read_text(encoding="utf-8"))
        config["model"]["wall_thickness_mm"] = 50
        with self.assertRaises(ParameterValidationError):
            ParameterSettings(config)

    def test_invalid_poisson_ratio_is_rejected(self):
        config = json.loads(CONFIG.read_text(encoding="utf-8"))
        config["material"]["poisson_ratio"] = 0.5
        with self.assertRaises(ParameterValidationError):
            ParameterSettings(config)

    def test_thick_wall_returns_warning(self):
        config = json.loads(CONFIG.read_text(encoding="utf-8"))
        config["model"]["wall_thickness_mm"] = 11
        warnings = validate_config(config)
        self.assertTrue(any(item.code == "THICK_WALL" for item in warnings))

    def test_non_active_case_returns_warning(self):
        config = json.loads(CONFIG.read_text(encoding="utf-8"))
        config["load_cases"][0]["active"] = False
        warnings = validate_config(config)
        self.assertTrue(any(item.code == "NO_ACTIVE_CASE" for item in warnings))

    def test_summary_contains_project_name(self):
        self.assertIn("直管内压应力分析", self.settings.summary())


if __name__ == "__main__":
    unittest.main()
