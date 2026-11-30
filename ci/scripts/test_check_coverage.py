"""Regression checks for native LLVM collection and component coverage gates."""
import argparse
from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import check_coverage as gate


def llvm_report(files):
    return {"type": "llvm.coverage.json.export", "data": [{"files": files}]}


def covered_file(lines=(10, 10), branches=(2, 2)):
    return {"filename": "components/example/src/example.cpp", "summary": {
        "lines": {"covered": lines[0], "count": lines[1]},
        "branches": {"covered": branches[0], "count": branches[1]},
    }}


class CollectionTests(unittest.TestCase):
    def test_merges_enabled_tests_and_uses_native_llvm_for_json_lcov_and_html(self):
        with TemporaryDirectory() as directory:
            build = Path(directory)
            (build / "CMakeCache.txt").write_text("CMAKE_CXX_COMPILER:FILEPATH=/tools/clang++\nCOVERAGE:BOOL=ON\n")
            binary = build / "test_example"
            binary.touch()
            profiles = build / "coverage/profiles/test_example"
            profiles.mkdir(parents=True)
            profile = profiles / "run.profraw"
            profile.touch()
            test = {"command": [str(binary)], "properties": [
                {"name": "ENVIRONMENT", "value": ["LLVM_PROFILE_FILE=profile"]},
            ]}
            disabled = {"command": [str(build / "disabled")], "properties": test["properties"] + [
                {"name": "DISABLED", "value": True},
            ]}
            metadata = {"tests": [test, test, disabled, {"command": ["python3"]}]}
            mapped = llvm_report([covered_file()])
            with patch.object(gate.subprocess, "check_output", side_effect=[json.dumps(metadata), json.dumps(mapped)]), patch.object(
                gate.subprocess, "run"
            ) as run, patch.object(gate.shutil, "which", side_effect=lambda name: name), patch.dict(
                gate.os.environ, {"LLVM_PROFDATA": "/tools/llvm-profdata"}
            ):
                result = gate.run_llvm_coverage(build, build / "coverage")
            self.assertEqual(result, build / "coverage/coverage.json")
            merge, export, lcov, html = [call.args[0] for call in run.call_args_list]
            self.assertEqual(merge[:3], ["/tools/llvm-profdata", "merge", "-sparse"])
            self.assertEqual(merge.count(str(profile)), 1)
            self.assertEqual(export[:2], ["/tools/llvm-cov", "export"])
            self.assertIn("-summary-only", export)
            self.assertEqual(lcov[:2], ["/tools/llvm-cov", "export"])
            self.assertIn("-format=lcov", lcov)
            self.assertIn(str(binary), lcov)
            self.assertEqual(html[:2], ["/tools/llvm-cov", "show"])
            self.assertIn("-format=html", html)
            self.assertIn("-show-branches=count", html)
            self.assertIn(str(binary), export)
            self.assertIn("--sources", export)
            self.assertTrue(all(call.kwargs["check"] for call in run.call_args_list))

    def test_missing_or_stale_profiles_fail_before_reporting(self):
        with TemporaryDirectory() as directory:
            build = Path(directory)
            (build / "CMakeCache.txt").write_text("CMAKE_CXX_COMPILER:FILEPATH=/tools/clang++\nCOVERAGE:BOOL=ON\n")
            binary = build / "test_example"
            binary.touch()
            profiles = build / "coverage/profiles/test_example"
            profiles.mkdir(parents=True)
            metadata = {"tests": [{"command": [str(binary)], "properties": [
                {"name": "ENVIRONMENT", "value": ["LLVM_PROFILE_FILE=profile"]},
            ]}]}
            for stale in (False, True):
                if stale:
                    profile = profiles / "old.profraw"
                    profile.touch()
                    gate.os.utime(profile, ns=(1, 1))
                with self.subTest(stale=stale), patch.object(gate.shutil, "which", return_value="tool"), patch.object(
                    gate.subprocess, "check_output", return_value=json.dumps(metadata)
                ), patch.object(gate.subprocess, "run") as run, self.assertRaisesRegex(SystemExit, "no current profiles"):
                    gate.run_llvm_coverage(build, build / "coverage")
                run.assert_not_called()


class ToolResolutionTests(unittest.TestCase):
    def test_env_overrides_macos_xcrun(self):
        with patch.object(gate.sys, "platform", "darwin"), patch.dict(
            gate.os.environ, {"LLVM_PROFDATA": "/tools/llvm-profdata"}
        ):
            self.assertEqual(
                gate.llvm_coverage_tools("/usr/bin/clang++"),
                (["/tools/llvm-profdata"], ["/tools/llvm-cov"]),
            )

    def test_macos_uses_xcrun(self):
        with patch.object(gate.sys, "platform", "darwin"), patch.dict(gate.os.environ):
            gate.os.environ.pop("LLVM_PROFDATA", None)
            self.assertEqual(
                gate.llvm_coverage_tools("/usr/bin/clang++"),
                (["xcrun", "llvm-profdata"], ["xcrun", "llvm-cov"]),
            )

    def test_linux_uses_tools_beside_compiler(self):
        with patch.object(gate.sys, "platform", "linux"), patch.dict(gate.os.environ), TemporaryDirectory() as directory:
            gate.os.environ.pop("LLVM_PROFDATA", None)
            clang = Path(directory) / "clang++"
            clang.touch()
            self.assertEqual(
                gate.llvm_coverage_tools(str(clang)),
                (
                    [str(clang.resolve().with_name("llvm-profdata"))],
                    [str(clang.resolve().with_name("llvm-cov"))],
                ),
            )


class GateTests(unittest.TestCase):
    def run_gate(self, files):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            component = root / "components/example"
            (component / "test").mkdir(parents=True)
            (component / "CMakeLists.txt").touch()
            (root / "blacklist.yaml").write_text("blacklist: []\n")
            (root / "thresholds.yaml").write_text("min_line_percent: 90\nmin_branch_percent: 90\n")
            (root / "build/coverage").mkdir(parents=True)
            (root / "build/coverage/coverage.json").write_text(json.dumps(llvm_report(files)))
            args = argparse.Namespace(build_dir=Path("build"), blacklist=Path("blacklist.yaml"), thresholds=Path("thresholds.yaml"), skip_report=True)
            output = StringIO()
            with patch.dict(gate.os.environ, {"GITHUB_STEP_SUMMARY": ""}), patch.object(
                gate, "REPO_ROOT", root
            ), patch.object(gate, "parse_args", return_value=args), redirect_stdout(output), redirect_stderr(output):
                result = gate.main()
            return result, output.getvalue()

    def test_gated_component_with_no_data_fails(self):
        result, output = self.run_gate([])
        self.assertEqual(result, 1)
        self.assertIn("no executable line coverage data", output)
        self.assertIn("❌ No data", output)

    def test_straight_line_component_needs_no_artificial_branches(self):
        result, _ = self.run_gate([covered_file(branches=(0, 0))])
        self.assertEqual(result, 0)

    def test_uncovered_branch_fails_even_when_all_lines_execute(self):
        result, output = self.run_gate([covered_file(branches=(1, 2))])
        self.assertEqual(result, 1)
        self.assertIn("branch 50.0%", output)

    def test_uncovered_lines_fail_even_when_all_branches_execute(self):
        result, output = self.run_gate([covered_file(lines=(8, 10))])
        self.assertEqual(result, 1)
        self.assertIn("line 80.0%", output)

    def test_generated_and_test_files_do_not_change_the_component_totals(self):
        generated = covered_file(lines=(0, 100), branches=(0, 100))
        generated["filename"] = "components/example/generated/code.cpp"
        test = {**generated, "filename": "components/example/test/test.cpp"}
        result, output = self.run_gate([covered_file(), generated, test])
        self.assertEqual(result, 0)
        self.assertIn("100.0% (10/10)", output)


class OverallSummaryTests(unittest.TestCase):
    def test_sums_gated_and_blacklisted_components(self):
        totals = {
            "components/gated_a": (90, 100, 18, 20),
            "components/gated_b": (45, 50, 9, 10),
            "components/bl_one": (10, 200, 2, 50),
        }
        blacklist = ["components/bl_one"]
        result = gate.overall_summary(totals, blacklist)
        self.assertEqual(result["gated"]["lines_covered"], 135)
        self.assertEqual(result["gated"]["lines_total"], 150)
        self.assertEqual(result["gated"]["branches_covered"], 27)
        self.assertEqual(result["gated"]["branches_total"], 30)
        self.assertEqual(result["gated"]["component_count"], 2)
        self.assertEqual(result["blacklisted"]["lines_covered"], 10)
        self.assertEqual(result["blacklisted"]["lines_total"], 200)
        self.assertEqual(result["blacklisted"]["component_count"], 1)
        self.assertEqual(result["overall"]["lines_covered"], 145)
        self.assertEqual(result["overall"]["lines_total"], 350)
        self.assertEqual(result["overall"]["branches_covered"], 29)
        self.assertEqual(result["overall"]["branches_total"], 80)
        self.assertEqual(result["overall"]["component_count"], 3)

    def test_empty_totals_returns_zero_counts_with_full_percent(self):
        result = gate.overall_summary({}, [])
        for key in ("overall", "gated", "blacklisted"):
            self.assertEqual(result[key]["lines_covered"], 0)
            self.assertEqual(result[key]["lines_total"], 0)
            self.assertEqual(result[key]["line_percent"], 100.0)
            self.assertEqual(result[key]["component_count"], 0)

    def test_blacklisted_breakdown_excludes_gated(self):
        totals = {
            "components/a": (50, 100, 10, 20),
            "components/b": (30, 100, 5, 20),
        }
        result = gate.overall_summary(totals, ["components/b"])
        self.assertEqual(result["gated"]["lines_covered"], 50)
        self.assertEqual(result["blacklisted"]["lines_covered"], 30)

    def test_overall_table_renders_all_rows(self):
        summary = gate.overall_summary(
            {"components/x": (80, 100, 16, 20), "components/y": (5, 100, 1, 20)},
            ["components/y"],
        )
        table = gate.overall_table(summary)
        self.assertIn("**All components**", table)
        self.assertIn("Gated (1 components)", table)
        self.assertIn("Blacklisted (1 components)", table)
        self.assertIn("85/200", table)

    def test_summary_json_round_trips(self):
        totals = {"components/a": (95, 100, 19, 20)}
        summary = gate.overall_summary(totals, [])
        with TemporaryDirectory() as d:
            gate.write_summary_json(summary, Path(d))
            loaded = json.loads((Path(d) / "summary.json").read_text())
        self.assertEqual(loaded["overall"]["lines_covered"], 95)
        self.assertEqual(loaded["gated"]["line_percent"], 95.0)

    def test_main_writes_summary_json(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            component = root / "components/example"
            (component / "test").mkdir(parents=True)
            (component / "CMakeLists.txt").touch()
            (root / "blacklist.yaml").write_text("blacklist: []\n")
            (root / "thresholds.yaml").write_text("min_line_percent: 90\nmin_branch_percent: 90\n")
            (root / "build/coverage").mkdir(parents=True)
            (root / "build/coverage/coverage.json").write_text(json.dumps(llvm_report([covered_file()])))
            args = argparse.Namespace(build_dir=Path("build"), blacklist=Path("blacklist.yaml"), thresholds=Path("thresholds.yaml"), skip_report=True)
            output = StringIO()
            with patch.dict(gate.os.environ, {"GITHUB_STEP_SUMMARY": ""}), patch.object(
                gate, "REPO_ROOT", root
            ), patch.object(gate, "parse_args", return_value=args), redirect_stdout(output), redirect_stderr(output):
                gate.main()
            summary_json = root / "build/coverage/summary.json"
            self.assertTrue(summary_json.is_file())
            loaded = json.loads(summary_json.read_text())
            self.assertIn("overall", loaded)
            self.assertIn("gated", loaded)
            self.assertIn("blacklisted", loaded)
            self.assertEqual(loaded["overall"]["lines_covered"], 10)

    def test_main_prints_overall_table(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            component = root / "components/example"
            (component / "test").mkdir(parents=True)
            (component / "CMakeLists.txt").touch()
            (root / "blacklist.yaml").write_text("blacklist: []\n")
            (root / "thresholds.yaml").write_text("min_line_percent: 90\nmin_branch_percent: 90\n")
            (root / "build/coverage").mkdir(parents=True)
            (root / "build/coverage/coverage.json").write_text(json.dumps(llvm_report([covered_file()])))
            args = argparse.Namespace(build_dir=Path("build"), blacklist=Path("blacklist.yaml"), thresholds=Path("thresholds.yaml"), skip_report=True)
            output = StringIO()
            with patch.dict(gate.os.environ, {"GITHUB_STEP_SUMMARY": ""}), patch.object(
                gate, "REPO_ROOT", root
            ), patch.object(gate, "parse_args", return_value=args), redirect_stdout(output), redirect_stderr(output):
                gate.main()
            self.assertIn("**All components**", output.getvalue())


if __name__ == "__main__":
    unittest.main()
