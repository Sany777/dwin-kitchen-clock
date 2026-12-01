"""Verify generated and deployed DWIN forecast backgrounds."""

from pathlib import Path
import re
import runpy
import struct

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
LAYOUT = runpy.run_path(str(ROOT / "AI_OTHER/generate_ui.py"))
MAIN_PICTURES = (0, *range(7, 19))
DETAILS_PICTURE = 25
FORECAST_COLUMNS = tuple(75 + column * 65 for column in range(6))
FORECAST_ROWS = (90, 130, 170, 210)


def check_grid(image, border, ink):
    for column in FORECAST_COLUMNS:
        assert image.getpixel((column, 52)) == border, column
        assert image.getpixel((column, 256)) == border, column
    for row in FORECAST_ROWS:
        assert image.getpixel((16, row)) == border, row
        assert image.getpixel((464, row)) == border, row
    for center in (72, 112, 152, 192, 232):
        icon = image.crop((27, center - 9, 57, center + 10))
        assert ink in icon.getdata(), center


def records_for(binary, picture):
    return sorted(
        record for record in struct.iter_unpack(">HHHHHHHBB", binary[:-2])
        if record[0] == picture
    )


def main():
    runpy.run_path(str(ROOT / "AI_OTHER/test_dwin_assets.py"))["main"]()
    config = (ROOT / "dwin/HMIConfig.bin").read_bytes()
    catalog = (ROOT / "dwin/DWprj.hmi").read_bytes()
    listed_commands = {int(code, 16) for code in re.findall(rb"^CMD[0-9]+=([0-9A-Fa-f]{4})=", catalog, re.M)}
    for zone in struct.iter_unpack(">HHHHHHHBB", config[:-2]):
        assert (zone[7] << 8) | zone[8] in listed_commands, zone
    for picture, command in ((5, 0x81), (6, 0x88)):
        targets = [zone[5] for zone in records_for(config, picture) if zone[7:] == (command, 0)]
        assert targets == [0xFF00], (picture, targets)

    for picture in range(len(LAYOUT["IMG_NAMES"])):
        name = LAYOUT["IMG_NAMES"][picture]
        for theme, paths in (("graphite", ("image", "image_graphite")),
                             ("light", ("image_light",))):
            rendered = LAYOUT["render_screen"](theme, picture, register_zones=(theme == "graphite"))
            palette = LAYOUT["THEMES"][theme]
            if picture == DETAILS_PICTURE:
                check_grid(rendered, palette["border"], palette["muted"])
                for folder in paths:
                    with Image.open(ROOT / "dwin" / folder / name) as deployed:
                        check_grid(deployed, palette["border"], palette["muted"])
            if theme == "graphite":
                active, alternate = (ROOT / "dwin" / folder / name for folder in paths)
                assert active.read_bytes() == alternate.read_bytes(), name

        generated_zones = sorted(zone[:-1] for zone in LAYOUT["TOUCH_ZONES"] if zone[0] == picture)
        assert generated_zones == records_for(config, picture), picture
        if picture in MAIN_PICTURES:
            assert any(zone[1:5] == (326, 130, 472, 264) and zone[7] == 0x09
                       for zone in generated_zones), picture


if __name__ == "__main__":
    main()
