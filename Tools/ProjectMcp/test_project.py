import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import catalog
from history import History


class CatalogTests(unittest.TestCase):
    def test_only_project_paths(self):
        for name in ["../DNF/Secret.fx", "C:/temp/file.cso", "//host/shader.fx",
                     "a.cso:other", r"..\other.fx", "Engine/./name.fx", "Engine/.. /file.fx"]:
            with self.subTest(name=name), self.assertRaises(ValueError):
                catalog.local_path(catalog.ROOT, name)
        with self.assertRaises(ValueError):
            catalog.document("NYPC", "../Save")
        with self.assertRaises(ValueError):
            catalog.inspect_shader("NYPC", "Other.cso")

    def test_pointers(self):
        obj = {"a/b": [{"~float": 0.25}]}
        self.assertEqual(0.25, catalog.walk_pointer(obj, "/a~1b/0/~0float"))
        for path in ("~/missing", "/a~1b/-1", "/a~1b/01", "/a~1b/4", "/a~2b"):
            with self.assertRaises(ValueError):
                catalog.walk_pointer(obj, path)

    def test_duplicate_keys_and_nonfinite_numbers(self):
        for source in ['{"a":1,"a":2}', '{"a":NaN}', '{"a":1e500}']:
            with self.assertRaises(ValueError):
                json.loads(source, object_pairs_hook=catalog.unique_object,
                           parse_float=catalog.finite_number, parse_constant=catalog.finite_number)

    def test_pixel_output_belongs_to_measured_pass(self):
        report = {"techniques": [{"name": "test", "passes": [
            {"name": "Default", "stages": []}, {"name": "Bloom", "stages": []}
        ]}], "pixelTest": {"executed": True, "pass": "Default"}}
        chosen = catalog.binary_summary(report, "Bloom")
        self.assertFalse(chosen["pixelTest"]["executed"])
        self.assertEqual("Default", chosen["referencePixelTest"]["pass"])
        self.assertTrue(catalog.binary_summary(report, "Default")["pixelTest"]["executed"])
        with self.assertRaises(ValueError):
            catalog.binary_summary(report, "Typo")


class HistoryTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.history = History(Path(scratch.name) / "results.sqlite3")

    def save(self, value, project="NYPC"):
        return self.history.measure(project, "inspect_json", {"document": "example"},
                                    lambda: {"path": "x.json", "sha256": str(value), "value": value})

    def test_history_order_reopen_and_compare(self):
        before, after = self.save(0), self.save(1)
        reopened = History(self.history.path)
        self.assertEqual(before, reopened.read(before["id"]))
        page = reopened.recent("NYPC", 1)
        self.assertEqual(after["id"], page["runs"][0]["id"])
        older = reopened.recent("NYPC", 1, page["nextOffset"])
        self.assertEqual(before["id"], older["runs"][0]["id"])
        self.assertIsNone(older["nextOffset"])
        diff = reopened.compare(before["id"], after["id"])
        self.assertEqual(["value"], diff["changedFields"])
        self.assertFalse(diff["sameFileBytes"])
        with self.assertRaises(ValueError):
            reopened.compare(before["id"], self.save(0, "LostArk")["id"])

    def test_failure_does_not_replace_previous_evidence(self):
        previous = self.save(1)
        with self.assertRaises(ValueError):
            self.save("x" * 50000)
        self.assertEqual(previous, self.history.read(previous["id"]))

    @patch("history.MAX_RUNS", 2)
    def test_limit_and_project_filter(self):
        old = self.save(1)
        self.save(2, "LostArk")
        self.save(3)
        self.assertEqual(1, len(self.history.recent("NYPC", 10)["runs"]))
        self.assertEqual(2, len(self.history.recent("", 10)["runs"]))
        with self.assertRaises(ValueError):
            self.history.read(old["id"])


if __name__ == "__main__":
    unittest.main()

