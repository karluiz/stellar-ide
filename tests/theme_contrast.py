#!/usr/bin/env python3
"""Every button of every theme can be read: 4.5:1 for its words on its fill, at rest, hovered and
pressed, over each ground it may stand on. Run by ctest; prints the pairs that fail (--all: every pair)."""
import sys, glob, os
import xml.etree.ElementTree as ET

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "ui")
FILES = sorted(glob.glob(os.path.join(ROOT, "themes", "*.xml"))) + [os.path.join(ROOT, "theme.xml")]
THEMES = {}
for path in FILES:
    root = ET.parse(path).getroot()
    THEMES[root.get("Name")] = (os.path.basename(path), root)

def rgba(text):
    text = text.lstrip("#")
    if len(text) == 6: text += "FF"
    return [int(text[i:i + 2], 16) / 255 for i in (0, 2, 4, 6)]

def over(top, ground):
    return [top[i] * top[3] + ground[i] * (1 - top[3]) for i in range(3)] + [1.0]

def luminance(c):
    v = [x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c[:3]]
    return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2]

def ratio(a, b):
    a, b = sorted((luminance(a), luminance(b)), reverse=True)
    return (a + 0.05) / (b + 0.05)

def resolve(name):
    """The roles and the button styles of a theme, over those of the one it is based on."""
    if name not in THEMES: return {}, []
    _, root = THEMES[name]
    roles, styles = resolve(root.get("Base"))
    roles, styles = dict(roles), list(styles)
    for key in ("Accent", "AccentText"):
        if root.get(key): roles[key] = root.get(key)
    colours = root.find("Colors")
    if colours is not None: roles.update(colours.attrib)
    styles += [s.attrib for s in root.findall("Style") if s.get("Widget") == "Button"]
    return roles, styles

KINDS = {"secondary": [], "quiet": ["quiet"], "danger": ["danger"], "quiet danger": ["quiet", "danger"],
         "destroy": ["destroy"], "header-action": ["header-action"], "send-button": ["send-button"]}
failed = 0
for name, (file, _) in sorted(THEMES.items()):
    roles, styles = resolve(name)
    grounds = {k: rgba(roles[k]) for k in ("Window", "Panel", "Popup", "Control") if k in roles}
    grounds = {k: v for k, v in grounds.items() if v[3] > 0.99}
    for kind, classes in KINDS.items():
        look = dict(roles)
        for style in styles:
            if not style.get("Class") or style["Class"] in classes: look.update(style)
        words = rgba(look["Text"])
        for state in ("Control", "ControlHovered", "ControlPressed"):
            for ground, colour in grounds.items():
                value = ratio(words, over(rgba(look[state]), colour))
                if value < 4.5: failed += 1
                if value < 4.5 or "--all" in sys.argv: print(f"{file:28} {kind:14} {state:15} on {ground:8} {value:5.2f}")
    if "Accent" in roles and "AccentText" in roles:
        value = ratio(rgba(roles["AccentText"]), rgba(roles["Accent"]))
        if value < 4.5: failed += 1
        if value < 4.5 or "--all" in sys.argv: print(f"{file:28} {'primary':14} {'Accent':15} {'':11} {value:5.2f}")
print("Every button can be read" if not failed else f"{failed} pairs under 4.5:1")
sys.exit(1 if failed else 0)
