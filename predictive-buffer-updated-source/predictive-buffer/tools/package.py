"""Package the built DLL into a .geode (a zip, laid out like the Geode CLI does).

usage: python3 -I tools/package.py <project dir> <built dll> <output .geode>
"""
import json
import os
import sys
import zipfile

project, dll, out = sys.argv[1:4]
os.makedirs(os.path.dirname(out), exist_ok=True)
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr(".geode_cache", json.dumps({"spritesheets": {}, "fonts": {}}, separators=(",", ":")))
    z.write(os.path.join(project, "about.md"), "about.md")
    z.write(dll, os.path.basename(dll))
    z.write(os.path.join(project, "mod.json"), "mod.json")
    logo = os.path.join(project, "logo.png")
    if os.path.exists(logo):
        z.write(logo, "logo.png")
print(f"packaged {out} ({os.path.getsize(out)} bytes)")
