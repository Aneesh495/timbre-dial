from pathlib import Path
import subprocess

folder = Path(__file__).parent / "diagrams"
for source in sorted(folder.glob("*.dot")):
    subprocess.run(["dot", "-Tpng", source, "-o", source.with_suffix(".png")], check=True)
