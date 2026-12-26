"""Regenerate src/ToolIcons.h (the 128 px PNG of each suite tool's app icon, for the Tools page) and src/ManagerLogo.h (the
Manager's own res/MkManager.png: top bar logo and Linux window icon).

    python tools/make_tool_icons.py            -> reads <workspace>/<Tool>/tool/res/<Tool>.ico, writes src/ToolIcons.h
    python tools/make_tool_icons.py --check    -> exit 1 if either header differs from the icon files

Run it after the engine's tools/make_suite_icons.py changes the tool icons. The workspace is the folder that holds
this repo and the tool repos side by side.
"""
import argparse
import os
import struct
import sys

TOOLS = ["MkEditor", "MkAudio", "MkUI", "MkRender", "MkQA", "MkFx"]  # Tools page order (App.cpp)
SIZE = 128
EDITOR_ICO = "../MealKit/editor/res/MkEditor.ico"  # the editor lives in the engine repo, beside tools/

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORKSPACE = os.path.dirname(HERE)
HEADER = os.path.join(HERE, "src", "ToolIcons.h")
LOGO_HEADER = os.path.join(HERE, "src", "ManagerLogo.h")
LOGO_PNG = os.path.join(HERE, "res", "MkManager.png")


def png_from_ico(path, size):
    data = open(path, "rb").read()
    count = struct.unpack_from("<H", data, 4)[0]
    for i in range(count):
        w, h, _, _, _, _, length, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        if w == size and h == size:
            image = data[offset:offset + length]
            if not image.startswith(b"\x89PNG"):
                sys.exit(f"{path}: the {size} px image is not a PNG")
            return image
    sys.exit(f"{path}: no {size} px image")


def header():
    out = [
        "#pragma once",
        "",
        "// App icons of the suite's tools (128 px PNGs) for the Tools page. Copied from each tool repo's tool/res/<Tool>.ico",
        "// (the Manager doesn't read tool files at run time) by tools/make_tool_icons.py; run it when those files change.",
        "#include <cstddef>",
        "",
        "namespace mkmanager {",
        "",
    ]
    for tool in TOOLS:
        rel = EDITOR_ICO if tool == "MkEditor" else f"{tool}/tool/res/{tool}.ico"
        image = png_from_ico(os.path.join(WORKSPACE, rel), SIZE)
        out.append(f"// {rel}")
        out.append(f"inline constexpr unsigned char kIcon{tool}[] = {{")
        for i in range(0, len(image), 24):
            out.append("    " + "".join(f"0x{b:02X}," for b in image[i:i + 24]))
        out.append("};")
        out.append("")
    out.append("} // namespace mkmanager")
    return "\n".join(out) + "\n"


def logo_header():
    png = open(LOGO_PNG, "rb").read()
    out = [
        "#pragma once",
        "",
        "// MkManager's own logo (128 px PNG) for the top bar and the Linux window icon. Copied from res/MkManager.png",
        "// (the file the Linux .desktop entry uses; written by the engine's tools/make_suite_icons.py) by tools/make_tool_icons.py;",
        "// the engine logo (MkKit's MealKitLogo.h) stays the default project icon.",
        "#include <cstddef>",
        "",
        "namespace mkmanager {",
        "",
        "inline constexpr unsigned char kManagerLogoPng[] = {",
    ]
    for i in range(0, len(png), 20):
        out.append("    " + " ".join(f"0x{b:02X}," for b in png[i:i + 20]))
    out += ["};", "", "} // namespace mkmanager"]
    return "\n".join(out) + "\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="only report whether the headers are current")
    args = parser.parse_args()
    stale = []
    for path, text in ((HEADER, header()), (LOGO_HEADER, logo_header())):
        current = open(path, encoding="utf-8", newline="").read() if os.path.exists(path) else ""
        name = os.path.basename(path)
        if text == current:
            print(f"{name} is current" if args.check else f"unchanged {path}")
            continue
        stale.append(name)
        if args.check:
            print(f"{name} is out of date: run tools/make_tool_icons.py")
            continue
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print("wrote", path)
    if args.check and stale:
        sys.exit(1)


if __name__ == "__main__":
    main()
