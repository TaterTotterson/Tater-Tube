"""Boot configuration checks that don't require the handheld or a toolchain."""
import importlib.util
from pathlib import Path
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("prepare_rg40xxh", ROOT / "scripts/prepare-rg40xxh-build.py")
prepare = importlib.util.module_from_spec(spec)
spec.loader.exec_module(prepare)

XML = """<rocknix><H700 dtb_prefix="allwinner">
<DDR4 fdt="dtb.img" fdt_type="fdt" mkimage_options="dtb,extlinux,uboot">
<file>sun50i-h700-anbernic-rg40xx-h</file><file>sun50i-h700-anbernic-rg40xx-h-v2-panel</file>
</DDR4>
<DDR3 fdt="dtb.img" fdt_type="fdt" fdt_overlays="ddr3.dtbo" mkimage_options="dtb,extlinux,uboot">
<file>sun50i-h700-anbernic-rg40xx-h</file><file>sun50i-h700-anbernic-rg40xx-h-v2-panel</file>
</DDR3></H700><RK3566 fdt="keep-this.dtb"/></rocknix>"""


class DeviceTreeSelectionTest(unittest.TestCase):
    def test_standard_panel_boots_without_manual_dtb_copy(self):
        root = ET.fromstring(prepare.patch_device_xml(XML, "DDR4", "standard"))
        self.assertEqual([e.tag for e in root.find("H700")], ["DDR4"])
        self.assertEqual(root.find("H700/DDR4").get("fdt"),
                         "device_trees/sun50i-h700-anbernic-rg40xx-h.dtb")
        self.assertEqual(root.find("RK3566").get("fdt"), "keep-this.dtb")

    def test_alternate_panel_and_memory_keep_boot_overlay(self):
        root = ET.fromstring(prepare.patch_device_xml(XML, "DDR3", "v2"))
        selected = root.find("H700/DDR3")
        self.assertIsNone(root.find("H700/DDR4"))
        self.assertEqual(selected.get("fdt_overlays"), "ddr3.dtbo")
        self.assertEqual(selected.get("fdt"),
                         "device_trees/sun50i-h700-anbernic-rg40xx-h-v2-panel.dtb")

    def test_upstream_missing_panel_fails_instead_of_building_wrong_display(self):
        with self.assertRaises(ValueError):
            prepare.patch_device_xml(XML.replace("-v2-panel", "-other-panel"), "DDR4", "v2")


if __name__ == "__main__":
    unittest.main()
