"""
tests/unit/test_unit_site.py — Checks for the product page (docs/site/index.html)
SPDX-License-Identifier: MIT  Copyright (c) 2026 EmbeddedOS Foundation

The page tells readers which commands to run and which headers to include.
These tests compare both with the CMake files, the presets, the source tree
and the built-in profiles, so that the page cannot name things that do not
exist.
"""
import html
import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CMAKE_FILES = [ROOT / "CMakeLists.txt", *sorted(ROOT.glob("*/CMakeLists.txt"))]


def _read(path):
    return path.read_text(encoding="utf-8")


def _find(pattern, text):
    return re.findall(pattern, text, re.DOTALL)


def _text(fragment):
    return html.unescape(re.sub(r"<[^>]+>", "", fragment)).strip()


PAGE = _read(ROOT / "docs" / "site" / "index.html")


class TestQuickStart(unittest.TestCase):
    def setUp(self):
        (block,) = _find(r"<pre><code>(.*?)</code></pre>", PAGE)
        lines = _text(block).splitlines()
        self.commands = [ln for ln in lines if ln and not ln.startswith("#")]
        self.presets = json.loads(_read(ROOT / "CMakePresets.json"))

    def test_cmake_options_exist(self):
        declared = set()
        for path in CMAKE_FILES:
            declared.update(_find(r"\boption\((\w+)", _read(path)))
        used = _find(r"-D(\w+)", "\n".join(self.commands))
        unknown = [n for n in used if n not in declared and not n.startswith("CMAKE_")]
        self.assertEqual(unknown, [], "options that no CMake file declares")

    def test_presets_exist(self):
        unknown = []
        for command in self.commands:
            kind = "buildPresets" if "--build" in command else "configurePresets"
            names = [p["name"] for p in self.presets[kind]]
            used = _find(r"--preset[ =](\S+)", command)
            unknown += [n for n in used if n not in names]
        self.assertEqual(unknown, [], "presets that CMakePresets.json does not have")

    def test_cortex_m4_commands_use_the_arm_toolchain(self):
        toolchains = {
            p["name"]: p["cacheVariables"].get("CMAKE_TOOLCHAIN_FILE", "")
            for p in self.presets["configurePresets"]
        }
        cortex_m4 = [c for c in self.commands if "cortex-m4" in c]
        configure = [c for c in cortex_m4 if "--build" not in c]
        self.assertTrue(configure, "no command configures a Cortex-M4 build")
        self.assertGreater(len(cortex_m4), len(configure), "no command builds it")
        host_builds = []
        for command in configure:
            used = _find(r"--preset[ =](\S+)", command)
            settings = command + "".join(toolchains.get(n, "") for n in used)
            if "toolchain-arm-cortex-m4.cmake" not in settings:
                host_builds.append(command)
        self.assertEqual(host_builds, [], "these build for the host, not a Cortex-M4")


class TestHeaderTable(unittest.TestCase):
    def setUp(self):
        (body,) = _find(r"<tbody>(.*?)</tbody>", PAGE)
        rows = [_find(r"<td>(.*?)</td>", row) for row in _find(r"<tr>(.*?)</tr>", body)]
        self.rows = [(_text(row[0]), _text(row[2])) for row in rows]
        self.assertTrue(self.rows)

    @staticmethod
    def _has_header(module, header):
        return any((d / header).is_file() for d in (module / "include", module))

    def test_headers_exist(self):
        modules = [path.parent for path in CMAKE_FILES]
        missing = [
            header
            for _, header in self.rows
            if not any(self._has_header(module, header) for module in modules)
        ]
        self.assertEqual(missing, [], "headers that are not in the repository")

    def test_each_library_has_its_header(self):
        libraries = {}
        for path in CMAKE_FILES:
            for name in _find(r"add_library\((\w+)", _read(path)):
                libraries[name] = path.parent
        wrong = [
            (library, header)
            for library, header in self.rows
            if library not in libraries
            or not self._has_header(libraries[library], header)
        ]
        self.assertEqual(wrong, [], "no such library, or the header is not in it")


class TestProfileCard(unittest.TestCase):
    def test_card_names_the_built_in_profiles(self):
        pattern = r"<h3>(\d+) Deployment Profiles</h3>\s*<p>(.*?)</p>"
        ((count, description),) = _find(pattern, PAGE)
        names = sorted(p.parent.name for p in ROOT.glob("profiles/*/profile.yaml"))
        missing = [name for name in names if name not in description]
        self.assertEqual(missing, [], "profiles that the card does not name")
        self.assertEqual(int(count), len(names))


if __name__ == "__main__":
    unittest.main()
