import tempfile
import unittest
from pathlib import Path
from launch_diagnostics import report


class LaunchDiagnostics(unittest.TestCase):
    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.write("mods/ViceHook.log", "[23:59:58.000] plugin vimp.asi loaded\n")

    def test_hook_loaded_without_a_tick(self):
        self.write("pilot.log", "\x1b[2m2026-12-19T02:59:58.100000Z\x1b[0m boot\n"
                   "2026-12-19T03:02:27.600000Z 11 draws/frame\n"
                   "PermissionError: [Errno 1] Operation not permitted\n")
        result = report(self.root)
        self.assertTrue(result["plugin_loaded"])
        self.assertIsNone(result["first_tick_after_plugin_s"])
        self.assertIsNone(result["client_up_after_plugin_s"])
        self.assertFalse(result["helper_started"])
        self.assertEqual(result["pilot_log_span_s"], 149.5)
        self.assertEqual(result["peak_draws_per_frame"], 11)
        self.assertTrue(result["permission_error_logged"])

    def test_success_crossing_midnight_with_other_page_rendered(self):
        self.write("mods/ViceHook.log", "[23:59:58.000] plugin vimp.asi loaded\n"
                   "[00:02:45.200] plugin scripts run in game script thread 8\n")
        self.write("mods/vimp-lab.log", "[00:02:45.230] VI:MP client up (fixture)\n"
                   "[00:02:45.500] nui: page of vimp-derby: html/index.html\n")
        self.write("pilot.log", "MetalSharp: vimp-nui-dispatch.exe was started by the game\n"
                   "finish Optional(vimppack://vimp-trainer/html/index.html)\n")
        result = report(self.root)
        self.assertAlmostEqual(result["first_tick_after_plugin_s"], 167.2)
        self.assertAlmostEqual(result["client_up_after_plugin_s"], 167.23)
        self.assertTrue(result["helper_started"])
        self.assertTrue(result["derby_page_announced"])
        self.assertFalse(result["derby_webkit_finish_logged"])
