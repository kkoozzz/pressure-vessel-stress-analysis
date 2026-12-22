import tempfile
import unittest
from pathlib import Path
import sys

MODULE = Path(__file__).resolve().parents[2] / "SourceCode" / "OperatorsModel"
sys.path.insert(0, str(MODULE))

from calculix_solver import (CalculiXAdapter, CalculiXInputError, CalculiXResultError,
                             parse_calculix_results, verify_against_thin_wall)
from parameter_settings import ParameterSettings


CONFIG = MODULE / "analysis_config.json"


class CalculiXIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.settings = ParameterSettings.from_file(CONFIG)

    def test_missing_model_is_reported(self):
        with tempfile.TemporaryDirectory() as directory:
            adapter = CalculiXAdapter(self.settings, work_directory=directory)
            with self.assertRaises(CalculiXInputError):
                adapter.build_input_deck()

    def test_deck_generation_with_fake_mesh(self):
        with tempfile.TemporaryDirectory() as directory:
            mesh = Path(directory) / "pipe.inp"
            mesh.write_text("*NODE\n1, 0, 0, 0\n*ELEMENT, TYPE=C3D8, ELSET=ALL_ELEMENTS\n1, 1,1,1,1,1,1,1,1\n", encoding="ascii")
            old = self.settings.config["model"]["model_file"]
            self.settings.config["model"]["model_file"] = str(mesh)
            adapter = CalculiXAdapter(self.settings, work_directory=directory)
            deck = adapter.build_input_deck("demo")
            text = deck.read_text(encoding="ascii")
            self.assertIn("*DSLOAD", text)
            self.assertIn("inner_wall, P, 2", text)
            self.assertIn("*SOLID SECTION", text)
            self.settings.config["model"]["model_file"] = old

    def test_result_parser_dat(self):
        with tempfile.TemporaryDirectory() as directory:
            dat = Path(directory) / "pipe.dat"
            dat.write_text("DISPLACEMENT U1 U2 U3 0.1 0.2 0.3\nSTRESS 1 2 18 9 0 0 0\n", encoding="ascii")
            result = parse_calculix_results(dat, None)
            self.assertAlmostEqual(result.max_displacement_mm, (0.1**2 + 0.2**2 + 0.3**2) ** 0.5)
            self.assertIsNotNone(result.max_von_mises_stress_MPa)

    def test_theory_check(self):
        check = verify_against_thin_wall(self.settings, 20.0, 10.0, tolerance_percent=10)
        self.assertAlmostEqual(check.hoop_stress_theory_MPa, 20.0)
        self.assertAlmostEqual(check.axial_stress_theory_MPa, 10.0)
        self.assertTrue(check.passed)

    def test_theory_check_failure(self):
        check = verify_against_thin_wall(self.settings, 35.0, 10.0, tolerance_percent=10)
        self.assertFalse(check.passed)

    def test_missing_result_is_reported(self):
        with tempfile.TemporaryDirectory() as directory:
            adapter = CalculiXAdapter(self.settings, work_directory=directory)
            with self.assertRaises(CalculiXResultError):
                adapter.read_results()


if __name__ == "__main__":
    unittest.main()
