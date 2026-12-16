#!/usr/bin/env python3
"""No widget keeps a colour copied from the theme: it would stay when the theme changes (a dark strip
on a light page). Give it the role instead: Rwidget_set_color_role, Rborder_set_outline_role,
Rimage_set_tint_role. Run by ctest; prints each copy that is not in ALLOWED."""
import glob, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "ui")
# function -> who gives it the new theme's colours
ALLOWED = {
    "App::paint_send": "its key holds the theme",
    "App::refresh_send_button": "its key holds the theme",
    "App::style_diff": "select_theme (blends two colours)",
    "App::apply_message_style": "select_theme (blends two colours)",
    "App::style_encore_frame": "encore_layout, from select_theme (caps the alpha)",
    "App::update_workflow_canvas_colors": "select_theme (a palette of its own)",
}
COPY = re.compile(r"\b(Rwidget_set_color|Rlabel_set_color|Rborder_set_background|Rborder_set_outline|Rimage_set_tint_color)\(.*\b\w+\[0\]")
OPENS = re.compile(r"^[A-Za-z].*?([\w:~]+)\(.*\{\s*$")
failed = 0
for path in sorted(glob.glob(os.path.join(ROOT, "*.cpp"))):
    function = ""
    for number, line in enumerate(open(path, encoding="utf-8"), 1):
        if found := OPENS.match(line): function = found.group(1)
        if COPY.search(line) and function not in ALLOWED:
            print(f"{os.path.basename(path)}:{number} {function}: {line.strip()}")
            failed += 1
print(f"{failed} copied theme colours" if failed else "Every widget follows the theme")
sys.exit(1 if failed else 0)
