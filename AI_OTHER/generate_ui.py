#!/usr/bin/env python3
"""Generate Graphite and Light-Slate 480x272 DWIN BMPs, HMIConfig.bin, DWprj.hmi, and touch guides."""

import os
import shutil
import struct
from PIL import Image, ImageDraw, ImageFont

W, H = 480, 272

FONT_REG_PATH = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
FONT_BOLD_PATH = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"

def load_font(size, bold=False):
    path = FONT_BOLD_PATH if bold else FONT_REG_PATH
    return ImageFont.truetype(path, size)

F10 = load_font(10)
F11 = load_font(11)
F12 = load_font(12)
F12B = load_font(12, True)
F13 = load_font(13)
F13B = load_font(13, True)
F14B = load_font(14, True)
F16B = load_font(16, True)
F18B = load_font(18, True)

THEMES = {
    "graphite": {
        "bg": (22, 27, 34),
        "header": (28, 35, 45),
        "card": (33, 40, 52),
        "card_alt": (39, 48, 62),
        "border": (58, 70, 89),
        "btn": (45, 55, 72),
        "btn_border": (78, 94, 118),
        "btn_green": (22, 83, 46),
        "btn_green_b": (34, 197, 94),
        "btn_red": (115, 30, 30),
        "btn_red_b": (239, 68, 68),
        "btn_blue": (30, 58, 128),
        "btn_blue_b": (59, 130, 246),
        "btn_amber": (110, 62, 16),
        "btn_amber_b": (245, 158, 11),
        "text": (241, 245, 249),
        "muted": (148, 163, 184),
        "accent": (56, 189, 248),
        "sun": (251, 191, 36),
        "moon": (196, 181, 253),
        "cloud": (203, 213, 225),
        "cloud_dark": (100, 116, 139),
        "rain": (56, 189, 248),
        "snow": (224, 242, 254),
        "thunder": (250, 204, 21),
    },
    "light": {
        "bg": (203, 213, 225),       # #CBD5E1 cool slate (not white)
        "header": (186, 199, 214),
        "card": (222, 229, 238),     # #DEE5EE
        "card_alt": (212, 221, 232),
        "border": (148, 163, 184),
        "btn": (208, 218, 230),
        "btn_border": (100, 116, 139),
        "btn_green": (187, 247, 208),
        "btn_green_b": (21, 128, 61),
        "btn_red": (254, 202, 202),
        "btn_red_b": (185, 28, 28),
        "btn_blue": (191, 219, 254),
        "btn_blue_b": (29, 78, 216),
        "btn_amber": (253, 230, 138),
        "btn_amber_b": (180, 83, 9),
        "text": (15, 23, 42),        # #0F172A deep ink
        "muted": (71, 85, 105),      # #475569
        "accent": (3, 105, 161),
        "sun": (217, 119, 6),
        "moon": (109, 40, 217),
        "cloud": (100, 116, 139),
        "cloud_dark": (51, 65, 85),
        "rain": (2, 132, 199),
        "snow": (14, 165, 233),
        "thunder": (202, 138, 4),
    },
}

IMG_NAMES = [
    "00_ST.bmp",
    "01_L.bmp",
    "02_H.bmp",
    "03_N.bmp",
    "04_C.bmp",
    "05_TIM1.bmp",
    "06_TIM2.bmp",
    "07_CLOUD.bmp",
    "08_CLODMOON.bmp",
    "09_CLOUDSOLEI.bmp",
    "10_DARKCLOUD.bmp",
    "11_FOG.bmp",
    "12_REIN.bmp",
    "13_MOONREIN.bmp",
    "14_SOLEIREIN.bmp",
    "15_SNOW.bmp",
    "16_THUNDER.bmp",
    "17_MOON.bmp",
    "18_SOLEI.bmp",
    "19_SEARCH.bmp",
    "20_NOTIF.bmp",
    "21_CUSTOM.bmp",
    "22_menu.bmp",
    "23_SHOW_INFO.bmp",
    "24_AP.bmp",
    "25_DETAILS.bmp",
    "26_INFO.bmp",
]

WEATHER_TINTS = {
    7: (121, 149, 181),    # Clouds
    8: (137, 121, 192),    # Moon and clouds
    9: (206, 163, 91),     # Sun and clouds
    10: (91, 111, 151),    # Overcast
    11: (142, 164, 167),   # Fog
    12: (39, 133, 180),    # Rain
    13: (91, 119, 197),    # Night rain
    14: (108, 160, 144),   # Sun and rain
    15: (125, 183, 207),   # Snow
    16: (135, 96, 180),    # Thunder
    17: (110, 101, 191),   # Clear night
    18: (219, 157, 67),    # Clear day
}

TOUCH_ZONES = []

def add_zone(pic, x1, y1, x2, y2, key_hi, key_lo=0x00, to_pic=0xFF00, label=""):
    TOUCH_ZONES.append((pic, x1, y1, x2, y2, to_pic, 0xFF00, key_hi, key_lo, label))

def rrect(draw, box, radius, fill, outline=None, width=1):
    draw.rounded_rectangle(box, radius=radius, fill=fill, outline=outline, width=width)

def text_center(draw, box, txt, font, fill):
    x1, y1, x2, y2 = box
    bb = draw.textbbox((0, 0), txt, font=font)
    tw, th = bb[2] - bb[0], bb[3] - bb[1]
    tx = x1 + (x2 - x1 - tw) // 2 - bb[0]
    ty = y1 + (y2 - y1 - th) // 2 - bb[1]
    draw.text((tx, ty), txt, font=font, fill=fill)

def draw_header(draw, t, title):
    draw.rectangle((0, 0, W, 36), fill=t["header"])
    draw.line((0, 36, W, 36), fill=t["border"], width=1)
    draw.text((14, 9), title, font=F16B, fill=t["text"])
    xbox = (438, 4, 474, 32)
    rrect(draw, xbox, 6, t["btn_red"], t["btn_red_b"], 1)
    text_center(draw, xbox, "X", F14B, t["text"])
    return xbox

def draw_button(draw, t, box, label, font=F13B, kind="default", radius=6):
    if kind == "green":
        fill, border = t["btn_green"], t["btn_green_b"]
    elif kind == "red":
        fill, border = t["btn_red"], t["btn_red_b"]
    elif kind == "blue":
        fill, border = t["btn_blue"], t["btn_blue_b"]
    elif kind == "amber":
        fill, border = t["btn_amber"], t["btn_amber_b"]
    else:
        fill, border = t["btn"], t["btn_border"]
    rrect(draw, box, radius, fill, border, 1)
    text_center(draw, box, label, font, t["text"])

def draw_weather_icon(draw, t, pic_id, cx, cy, background):
    """Draw crisp vector-like weather icons centered at (cx, cy)."""
    def sun(sx, sy, r):
        draw.ellipse((sx - r, sy - r, sx + r, sy + r), fill=t["sun"])
        for dx, dy in [(1,0),(-1,0),(0,1),(0,-1),(0.7,0.7),(-0.7,0.7),(0.7,-0.7),(-0.7,-0.7)]:
            draw.line((sx + dx*(r+3), sy + dy*(r+3), sx + dx*(r+7), sy + dy*(r+7)), fill=t["sun"], width=2)

    def moon(mx, my, r):
        draw.ellipse((mx - r, my - r, mx + r, my + r), fill=t["moon"])
        draw.ellipse((mx - r + 7, my - r - 3, mx + r + 7, my + r - 3), fill=background)

    def cloud(kx, ky, color):
        draw.ellipse((kx - 22, ky - 6, kx + 2, ky + 16), fill=color)
        draw.ellipse((kx - 10, ky - 16, kx + 18, ky + 12), fill=color)
        draw.ellipse((kx + 4, ky - 6, kx + 26, ky + 16), fill=color)
        draw.rectangle((kx - 14, ky + 4, kx + 18, ky + 16), fill=color)

    def drops(kx, ky):
        for ox in (-12, 0, 12):
            draw.line((kx + ox, ky + 18, kx + ox - 3, ky + 26), fill=t["rain"], width=2)

    if pic_id == 0:  # NO_WEATHER
        draw.ellipse((cx - 18, cy - 18, cx + 18, cy + 18), outline=t["muted"], width=2)
        text_center(draw, (cx - 18, cy - 18, cx + 18, cy + 18), "--", F16B, t["muted"])
    elif pic_id == 7:  # CLOUD
        cloud(cx, cy, t["cloud"])
    elif pic_id == 8:  # CLODMOON
        moon(cx + 10, cy - 12, 11)
        cloud(cx - 2, cy + 4, t["cloud"])
    elif pic_id == 9:  # CLOUDSOLEI
        sun(cx + 12, cy - 12, 10)
        cloud(cx - 2, cy + 4, t["cloud"])
    elif pic_id == 10:  # DARKCLOUD
        cloud(cx, cy, t["cloud_dark"])
    elif pic_id == 11:  # FOG
        cloud(cx, cy - 6, t["cloud"])
        for fy in (cy + 12, cy + 18, cy + 24):
            draw.line((cx - 20, fy, cx + 20, fy), fill=t["muted"], width=2)
    elif pic_id == 12:  # RAIN
        cloud(cx, cy - 4, t["cloud_dark"])
        drops(cx, cy - 4)
    elif pic_id == 13:  # MOONREIN
        moon(cx + 12, cy - 14, 10)
        cloud(cx - 2, cy - 2, t["cloud_dark"])
        drops(cx - 2, cy - 2)
    elif pic_id == 14:  # SOLEIREIN
        sun(cx + 12, cy - 14, 9)
        cloud(cx - 2, cy - 2, t["cloud"])
        drops(cx - 2, cy - 2)
    elif pic_id == 15:  # SNOW
        cloud(cx, cy - 4, t["cloud"])
        for ox in (-12, 0, 12):
            draw.ellipse((cx + ox - 2, cy + 16, cx + ox + 2, cy + 20), fill=t["snow"])
    elif pic_id == 16:  # THUNDER
        cloud(cx, cy - 6, t["cloud_dark"])
        draw.polygon([(cx + 2, cy + 10), (cx - 6, cy + 20), (cx + 1, cy + 20), (cx - 4, cy + 30), (cx + 9, cy + 17), (cx + 2, cy + 17)], fill=t["thunder"])
    elif pic_id == 17:  # MOON
        moon(cx, cy, 16)
    elif pic_id == 18:  # SOLEI
        sun(cx, cy, 15)

def mix_color(base, tint, tint_percent):
    return tuple((a * (100 - tint_percent) + b * tint_percent) // 100
                 for a, b in zip(base, tint))


def draw_main_timer(draw, t):
    rrect(draw, (326, 130, 472, 264), 10, t["card"], t["border"], 1)
    ink = t["muted"]
    draw.ellipse((364, 189, 380, 205), outline=ink, width=1)
    draw.line((369, 186, 375, 186), fill=ink, width=1)
    draw.line(((372, 192), (372, 197), (376, 199)), fill=ink, width=1)
    text_center(draw, (386, 187, 432, 207), "Timer", F12, ink)


def build_main_screen(draw, t, pic_id, register_zones=False):
    tint = WEATHER_TINTS.get(pic_id)
    weather_card = t["card"]
    weather_tile = t["card_alt"]
    weather_border = t["border"]
    if tint is not None:
        weather_card = mix_color(weather_card, tint, 9)
        weather_tile = mix_color(weather_tile, tint, 22)
        weather_border = mix_color(weather_border, tint, 42)

    rrect(draw, (8, 8, 318, 122), 10, weather_card, weather_border, 1)
    draw.text((20, 16), "Temp", font=F12, fill=t["muted"])
    draw.text((20, 40), "Feels", font=F12, fill=t["muted"])
    draw.text((20, 64), "Rain", font=F12, fill=t["muted"])
    draw.line((163, 16, 163, 80), fill=weather_border)
    draw.line((20, 83, 306, 83), fill=weather_border)
    draw.text((175, 16), "USD", font=F12, fill=t["muted"])
    draw.text((175, 40), "EUR", font=F12, fill=t["muted"])
    draw.text((175, 64), "UAH", font=F12, fill=t["muted"])
    draw.text((211, 64), "Buy / Sell", font=F12, fill=t["muted"])

    rrect(draw, (8, 130, 318, 264), 10, t["card"], t["border"], 1)
    draw.text((20, 240), "Sun:", font=F12, fill=t["muted"])

    rrect(draw, (326, 8, 472, 122), 10, weather_tile, weather_border, 1)
    if tint is not None:
        rrect(draw, (375, 85, 423, 87), 1, weather_border)
    draw_weather_icon(draw, t, pic_id, 399, 54, weather_tile)
    text_center(draw, (326, 98, 472, 118), "Forecast >", F11, t["muted"])

    draw_main_timer(draw, t)

    if register_zones:
        add_zone(pic_id, 8, 8, 318, 264, 0x8F, 0x00, 0xFF00, "MENU")
        add_zone(pic_id, 326, 8, 472, 122, 0x8C, 0x00, 0xFF00, "DETAILS")
        add_zone(pic_id, 326, 130, 472, 264, 0x09, 0x00, 0xFF00, "TIMER")

def draw_forecast_thermometer(draw, cx, cy, color):
    draw.rounded_rectangle((cx - 3, cy - 9, cx + 3, cy + 5), 3, outline=color, width=2)
    draw.ellipse((cx - 4, cy + 2, cx + 4, cy + 10), fill=color)
    draw.line((cx, cy - 3, cx, cy + 6), fill=color, width=2)


def draw_forecast_icons(draw, color):
    cx = 41
    draw.ellipse((cx - 9, 63, cx + 9, 81), outline=color, width=2)
    draw.line(((cx, 66), (cx, 72), (cx + 5, 74)), fill=color, width=2)

    draw_forecast_thermometer(draw, cx, 112, color)
    draw_forecast_thermometer(draw, cx + 7, 152, color)
    draw.ellipse((cx - 11, 143, cx - 5, 149), fill=color)
    draw.line(((cx - 13, 156), (cx - 8, 151), (cx - 3, 156)), fill=color, width=2)
    draw.line((cx - 8, 151, cx - 8, 161), fill=color, width=2)

    draw.polygon(((cx, 182), (cx - 7, 193), (cx + 7, 193)), fill=color)
    draw.ellipse((cx - 7, 186, cx + 7, 201), fill=color)

    draw.line((cx - 11, 227, cx + 5, 227), fill=color, width=2)
    draw.arc((cx + 1, 219, cx + 9, 227), 270, 90, fill=color, width=2)
    draw.line((cx - 12, 232, cx + 9, 232), fill=color, width=2)
    draw.line((cx - 7, 237, cx + 5, 237), fill=color, width=2)
    draw.arc((cx + 1, 237, cx + 9, 245), 270, 90, fill=color, width=2)


def build_details_screen(draw, t, register_zones=False):
    draw_header(draw, t, "")
    rrect(draw, (8, 44, 472, 264), 8, t["card"], t["border"], 1)
    draw_forecast_icons(draw, t["muted"])
    for column in range(6):
        separator_x = 75 + column * 65
        draw.line((separator_x, 52, separator_x, 256), fill=t["border"])
    for separator_y in (90, 130, 170, 210):
        draw.line((16, separator_y, 464, separator_y), fill=t["border"])

    if register_zones:
        add_zone(25, 438, 4, 474, 32, 0x8C, 0x00, 0xFF00, "CLOSE_DETAILS")
        add_zone(25, 8, 44, 472, 264, 0x8C, 0x00, 0xFF00, "BACK_MAIN")

def build_menu_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Menu")
    tiles = [
        ("Clock", 0x02, 4, "blue"),
        ("Network", 0x04, 1, "blue"),
        ("Alarms", 0x06, 20, "amber"),
        ("Timer", 0x09, 5, "green"),
        ("Colors", 0x05, 21, "default"),
        ("Status", 0x08, 23, "default"),
        ("AP Web", 0x07, 24, "default"),
        ("Info", 0x0A, 26, "default"),
    ]
    for idx, (label, key_hi, to_pic, kind) in enumerate(tiles):
        r = idx // 4
        c = idx % 4
        x1 = 10 + c * 117
        y1 = 46 + r * 110
        x2 = x1 + 109
        y2 = y1 + 100
        draw_button(draw, t, (x1, y1, x2, y2), label, font=F14B, kind=kind, radius=10)
        if register_zones:
            add_zone(22, x1, y1, x2, y2, key_hi, 0x00, 0xFF00, label)
    if register_zones:
        add_zone(22, 438, 4, 474, 32, 0x8F, 0x00, 0xFF00, "CLOSE_MENU")

def build_clock_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Clock & Time")
    rrect(draw, (8, 42, 472, 78), 8, t["card"], t["border"], 1)
    draw_button(draw, t, (14, 46, 118, 74), "", F12B, "blue")  # SNTP/Manual printed by ESP32
    draw_button(draw, t, (336, 46, 372, 74), "-", F14B)
    draw_button(draw, t, (428, 46, 464, 74), "+", F14B)

    rrect(draw, (8, 84, 472, 166), 8, t["card"], t["border"], 1)
    fields = [
        ("Year", 0x40), ("Month", 0x41), ("Day", 0x42),
        ("Hour", 0x43), ("Min", 0x44), ("Sec", 0x45),
    ]
    for idx, (lbl, k) in enumerate(fields):
        row = idx // 3
        col = idx % 3
        x1 = 16 + col * 152
        y1 = 90 + row * 38
        x2 = x1 + 144
        y2 = y1 + 32
        rrect(draw, (x1, y1, x2, y2), 6, t["card_alt"], t["border"], 1)
        draw.text((x1 + 8, y1 + 9), lbl, font=F12, fill=t["muted"])
        if register_zones:
            add_zone(4, x1, y1, x2, y2, k, 0x00, 4, lbl)

    for d in range(10):
        row = d // 5
        col = d % 5
        x1 = 12 + col * 64
        y1 = 174 + row * 46
        x2 = x1 + 58
        y2 = y1 + 40
        draw_button(draw, t, (x1, y1, x2, y2), str(d), F16B)
        if register_zones:
            add_zone(4, x1, y1, x2, y2, 0x00, ord(str(d)), 4, f"NUM_{d}")

    draw_button(draw, t, (342, 174, 468, 214), "Sync time", F13B, "amber")
    draw_button(draw, t, (342, 220, 468, 260), "Set", F14B, "green")

    if register_zones:
        add_zone(4, 14, 46, 118, 74, 0x20, 0x00, 4, "TOGGLE_SNTP")
        add_zone(4, 336, 46, 372, 74, 0x8B, 0x00, 4, "OFFSET_DEC")
        add_zone(4, 428, 46, 464, 74, 0x8A, 0x00, 4, "OFFSET_INC")
        add_zone(4, 342, 174, 468, 214, 0x83, 0x00, 4, "SYNC_TIME")
        add_zone(4, 342, 220, 468, 260, 0x81, 0x00, 4, "SET_CLOCK")
        add_zone(4, 438, 4, 474, 32, 0x01, 0x00, 0xFF00, "HOME")

def build_timer_stop_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Timer Setup")
    labels = [("Hours", 0x40), ("Minutes", 0x41), ("Seconds", 0x42)]
    for i, (lbl, k) in enumerate(labels):
        x1 = 14 + i * 154
        x2 = x1 + 144
        rrect(draw, (x1, 46, x2, 134), 10, t["card"], t["border"], 1)
        text_center(draw, (x1, 50, x2, 68), lbl, F12, t["muted"])
        if register_zones:
            add_zone(5, x1, 46, x2, 134, k, 0x00, 5, lbl)

    draw_button(draw, t, (12, 150, 118, 258), "Reset", F14B, "red", radius=8)
    for d in range(10):
        row = d // 5
        col = d % 5
        x1 = 132 + col * 44
        y1 = 150 + row * 56
        x2 = x1 + 40
        y2 = y1 + 50
        draw_button(draw, t, (x1, y1, x2, y2), str(d), F16B)
        if register_zones:
            add_zone(5, x1, y1, x2, y2, 0x00, ord(str(d)), 5, f"NUM_{d}")
    draw_button(draw, t, (362, 150, 468, 258), "Start", F14B, "green", radius=8)

    if register_zones:
        add_zone(5, 12, 150, 118, 258, 0x85, 0x00, 5, "CLEAR")
        add_zone(5, 362, 150, 468, 258, 0x81, 0x00, 0xFF00, "START")
        add_zone(5, 438, 4, 474, 32, 0x01, 0x00, 0xFF00, "HOME")

def build_timer_run_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Timer Running")
    rrect(draw, (16, 46, 464, 258), 12, t["card"], t["border"], 1)
    text_center(draw, (16, 228, 464, 252), "Tap to pause", F12, t["muted"])
    if register_zones:
        add_zone(6, 16, 46, 464, 258, 0x88, 0x00, 0xFF00, "PAUSE")
        add_zone(6, 438, 4, 474, 32, 0x01, 0x00, 0xFF00, "HOME")

def build_notif_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Alarms & Notifications")
    # Left panel: 7 days
    rrect(draw, (8, 42, 154, 266), 8, t["card"], t["border"], 1)
    for d in range(7):
        y1 = 47 + d * 31
        y2 = y1 + 27
        rrect(draw, (12, y1, 90, y2), 5, t["card_alt"], t["border"], 1)
        rrect(draw, (94, y1, 150, y2), 5, t["btn"], t["btn_border"], 1)
        if register_zones:
            add_zone(20, 12, y1, 90, y2, 0x60 + d, 0x00, 20, f"DAY_{d}")
            add_zone(20, 94, y1, 150, y2, 0x70 + d, 0x00, 20, f"TOGGLE_DAY_{d}")

    # Right top: 4 alarms
    rrect(draw, (162, 42, 472, 178), 8, t["card"], t["border"], 1)
    rrect(draw, (168, 46, 356, 70), 5, t["card_alt"], t["border"], 1)
    if register_zones:
        add_zone(20, 168, 46, 356, 70, 0x24, 0x00, 20, "TOGGLE_CUR_DAY")
    for n in range(4):
        y1 = 74 + n * 25
        y2 = y1 + 22
        rrect(draw, (172, y1, 232, y2), 4, t["card_alt"], t["border"], 1)
        draw.text((238, y1 + 2), ":", font=F14B, fill=t["muted"])
        rrect(draw, (248, y1, 308, y2), 4, t["card_alt"], t["border"], 1)
        rrect(draw, (322, y1, 464, y2), 4, t["btn"], t["btn_border"], 1)
        if register_zones:
            add_zone(20, 172, y1, 232, y2, 0x40 + n * 2, 0x00, 20, f"H_{n}")
            add_zone(20, 248, y1, 308, y2, 0x40 + n * 2 + 1, 0x00, 20, f"M_{n}")
            add_zone(20, 322, y1, 464, y2, 0x20 + n, 0x00, 20, f"TOGGLE_{n}")

    # Right bottom: keypad + Set
    for d in range(10):
        row = d // 5
        col = d % 5
        x1 = 162 + col * 44
        y1 = 184 + row * 42
        x2 = x1 + 40
        y2 = y1 + 38
        draw_button(draw, t, (x1, y1, x2, y2), str(d), F14B)
        if register_zones:
            add_zone(20, x1, y1, x2, y2, 0x00, ord(str(d)), 20, f"NUM_{d}")
    draw_button(draw, t, (388, 184, 472, 264), "Set", F14B, "green")
    if register_zones:
        add_zone(20, 388, 184, 472, 264, 0x81, 0x00, 20, "SET_NOTIF")
        add_zone(20, 438, 4, 474, 32, 0x01, 0x00, 0xFF00, "HOME")

def build_color_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Display Colors")
    tabs = [("Clock", 0x40), ("Desc", 0x41), ("Info", 0x42)]
    for i, (lbl, k) in enumerate(tabs):
        x1 = 12 + i * 154
        x2 = x1 + 144
        rrect(draw, (x1, 44, x2, 74), 6, t["card"], t["border"], 1)
        if register_zones:
            add_zone(21, x1, 44, x2, 74, k, 0x00, 21, lbl)

    rrect(draw, (12, 82, 468, 214), 8, t["card"], t["border"], 1)
    for idx in range(10):
        col = idx // 5
        row = idx % 5
        x1 = 20 + col * 224
        y1 = 88 + row * 24
        x2 = x1 + 214
        y2 = y1 + 21
        rrect(draw, (x1, y1, x2, y2), 4, t["card_alt"], t["border"], 1)
        if register_zones:
            add_zone(21, x1, y1, x2, y2, 0x20 + idx, 0x00, 21, f"COLOR_{idx}")

    draw_button(draw, t, (12, 222, 180, 262), "", F13B, "blue")
    draw_button(draw, t, (310, 222, 468, 262), "Save Colors", F13B, "green")
    if register_zones:
        add_zone(21, 12, 222, 180, 262, 0x2A, 0x00, 21, "THEME_TOGGLE")
        add_zone(21, 310, 222, 468, 262, 0x81, 0x00, 0xFF00, "SET_COLOR")
        add_zone(21, 438, 4, 474, 32, 0x01, 0x00, 0xFF00, "HOME")

def build_search_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Select Wi-Fi")
    draw_button(draw, t, (340, 4, 430, 32), "Rescan", F12B, "blue")
    rrect(draw, (8, 40, 472, 232), 8, t["card"], t["border"], 1)
    draw.text((16, 44), "N | SSID             | Signal | Ch | Auth", font=F12B, fill=t["muted"])
    draw.line((12, 62, 468, 62), fill=t["border"], width=1)
    for i in range(9):
        y1 = 64 + i * 18
        y2 = y1 + 17
        if register_zones:
            add_zone(19, 10, y1, 470, y2, 0x40 + i, 0x00, 19, f"SSID_{i}")

    draw_button(draw, t, (362, 236, 472, 266), "Next / Prev", F12B, "amber")
    if register_zones:
        add_zone(19, 340, 4, 430, 32, 0x83, 0x00, 19, "RESCAN")
        add_zone(19, 362, 236, 472, 266, 0x86, 0x00, 19, "NEXT")
        add_zone(19, 438, 4, 474, 32, 0x04, 0x00, 0xFF00, "BACK_SET")

def build_settings_screen(draw, t, pic_id, register_zones=False):
    draw_header(draw, t, "Network & Weather")
    draw_button(draw, t, (346, 4, 432, 32), "Scan WiFi", F12B, "blue")
    rrect(draw, (8, 40, 472, 162), 8, t["card"], t["border"], 1)
    for i in range(4):
        y1 = 68 + i * 23
        y2 = y1 + 21
        rrect(draw, (14, y1, 466, y2), 4, t["card_alt"], t["border"], 1)
        if register_zones:
            add_zone(pic_id, 14, y1, 466, y2, 0x40 + i, 0x00, pic_id, f"FIELD_{i}")

    if pic_id == 1:
        rows = ["abcdefghijklm", "nopqrstuvwxyz"]
        mode_btns = [("ABC", 0x90, 2), ("#12", 0x8E, 3)]
    elif pic_id == 2:
        rows = ["ABCDEFGHIJKLM", "NOPQRSTUVWXYZ"]
        mode_btns = [("abc", 0x8D, 1), ("#12", 0x8E, 3)]
    else:
        rows = ["0123456789.-_", "!@#$%&*+/?:=~"]
        mode_btns = [("abc", 0x8D, 1), ("ABC", 0x90, 2)]

    for r_idx, chars in enumerate(rows):
        y1 = 168 + r_idx * 34
        y2 = y1 + 30
        for c_idx, ch in enumerate(chars):
            x1 = 8 + c_idx * 36
            x2 = x1 + 33
            draw_button(draw, t, (x1, y1, x2, y2), ch, F14B)
            if register_zones:
                add_zone(pic_id, x1, y1, x2, y2, 0x00, ord(ch), pic_id, f"CH_{ch}")

    # Bottom control row
    y1, y2 = 236, 268
    x = 8
    for lbl, k_hi, to_p in mode_btns:
        draw_button(draw, t, (x, y1, x + 54, y2), lbl, F12B, "blue")
        if register_zones:
            add_zone(pic_id, x, y1, x + 54, y2, k_hi, 0x00, to_p, lbl)
        x += 58

    ctrl = [("Space", 0x00, ord(" "), 64, "default"),
            ("Back", 0x82, 0x00, 60, "red"),
            ("Del", 0x80, 0x00, 50, "red"),
            ("Test", 0x83, 0x00, 58, "amber"),
            ("Save", 0x81, 0x00, 96, "green")]
    for lbl, k_hi, k_lo, w, kind in ctrl:
        draw_button(draw, t, (x, y1, x + w, y2), lbl, F12B, kind)
        if register_zones:
            add_zone(pic_id, x, y1, x + w, y2, k_hi, k_lo, pic_id, lbl)
        x += w + 4

    if register_zones:
        add_zone(pic_id, 346, 4, 432, 32, 0x03, 0x00, 0xFF00, "SCAN_WIFI")
        add_zone(pic_id, 438, 4, 474, 32, 0x01, 0x00, 0xFF00, "HOME")

def build_state_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Device Status")
    rrect(draw, (8, 42, 326, 214), 8, t["card"], t["border"], 1)
    toggles = [("Security", 0x21), ("Sound", 0x22), ("SNTP", 0x23)]
    for i, (lbl, k) in enumerate(toggles):
        y1 = 42 + i * 58
        y2 = y1 + 52
        rrect(draw, (334, y1, 472, y2), 8, t["card_alt"], t["border"], 1)
        draw.text((344, y1 + 8), lbl, font=F12, fill=t["muted"])
        if register_zones:
            add_zone(23, 334, y1, 472, y2, k, 0x00, 23, lbl)

    draw_button(draw, t, (8, 222, 160, 264), "Update", F14B, "amber")
    draw_button(draw, t, (172, 222, 326, 264), "Save", F14B, "green")
    if register_zones:
        add_zone(23, 8, 222, 160, 264, 0x83, 0x00, 23, "UPDATE")
        add_zone(23, 172, 222, 326, 264, 0x81, 0x00, 23, "SAVE")
        add_zone(23, 438, 4, 474, 32, 0x01, 0x00, 0xFF00, "HOME")

def build_ap_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Web Config Server (AP)")
    rrect(draw, (12, 46, 468, 260), 10, t["card"], t["border"], 1)
    if register_zones:
        add_zone(24, 438, 4, 474, 32, 0x01, 0x00, 0xFF00, "HOME")

def build_info_screen(draw, t, register_zones=False):
    draw_header(draw, t, "Device Information")
    rrect(draw, (8, 42, 472, 264), 10, t["card"], t["border"], 1)
    if register_zones:
        add_zone(26, 438, 4, 474, 32, 0x01, 0x00, 0xFF00, "HOME")

def render_screen(theme_name, pic_id, register_zones=False):
    t = THEMES[theme_name]
    im = Image.new("RGB", (W, H), t["bg"])
    draw = ImageDraw.Draw(im)

    if pic_id in (0, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18):
        build_main_screen(draw, t, pic_id, register_zones)
    elif pic_id in (1, 2, 3):
        build_settings_screen(draw, t, pic_id, register_zones)
    elif pic_id == 4:
        build_clock_screen(draw, t, register_zones)
    elif pic_id == 5:
        build_timer_stop_screen(draw, t, register_zones)
    elif pic_id == 6:
        build_timer_run_screen(draw, t, register_zones)
    elif pic_id == 19:
        build_search_screen(draw, t, register_zones)
    elif pic_id == 20:
        build_notif_screen(draw, t, register_zones)
    elif pic_id == 21:
        build_color_screen(draw, t, register_zones)
    elif pic_id == 22:
        build_menu_screen(draw, t, register_zones)
    elif pic_id == 23:
        build_state_screen(draw, t, register_zones)
    elif pic_id == 24:
        build_ap_screen(draw, t, register_zones)
    elif pic_id == 25:
        build_details_screen(draw, t, register_zones)
    elif pic_id == 26:
        build_info_screen(draw, t, register_zones)
    return im

def main():
    os.makedirs("dwin/image_graphite", exist_ok=True)
    os.makedirs("dwin/image_light", exist_ok=True)
    os.makedirs("dwin/image", exist_ok=True)
    os.makedirs("dwin/guide", exist_ok=True)

    for idx, fname in enumerate(IMG_NAMES):
        im_g = render_screen("graphite", idx, register_zones=True)
        im_g.save(f"dwin/image_graphite/{fname}", format="BMP")
        im_g.save(f"dwin/image/{fname}", format="BMP")

        im_l = render_screen("light", idx, register_zones=False)
        im_l.save(f"dwin/image_light/{fname}", format="BMP")

        # Save guide PNG with touch zones overlaid
        guide = im_g.copy()
        gd = ImageDraw.Draw(guide)
        for z in TOUCH_ZONES:
            if z[0] == idx:
                _, x1, y1, x2, y2, to_p, _, khi, klo, lbl = z
                gd.rectangle((x1, y1, x2, y2), outline=(250, 204, 21), width=1)
                tag = f"{lbl}:{khi:02X}{klo:02X}"
                gd.text((x1 + 2, y1 + 1), tag, font=F10, fill=(250, 204, 21))
        guide.save(f"dwin/guide/{fname.replace('.bmp', '.png')}", format="PNG")

    # Write HMIConfig.bin
    with open("dwin/HMIConfig.bin", "wb") as f:
        for pic, x1, y1, x2, y2, to_p, dmode, khi, klo, _ in TOUCH_ZONES:
            f.write(struct.pack(">HHHHHHHBB", pic, x1, y1, x2, y2, to_p, dmode, khi, klo))
        f.write(b"\xff\xff")

    print(f"Generated {len(IMG_NAMES)} BMPs per theme, {len(TOUCH_ZONES)} touch zones in HMIConfig.bin.")

if __name__ == "__main__":
    main()
