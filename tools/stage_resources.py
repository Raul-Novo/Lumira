# SPDX-License-Identifier: MIT
"""Stage declared resources into a build tree for a future native installer."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]


def stage(destination: Path):
    destination = destination.resolve()
    if not destination.is_relative_to(ROOT / "build"):
        raise ValueError("Resource staging must stay under build/")
    manifest_path = ROOT / "assets/resources.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest["version"] != 1:
        raise ValueError("Unsupported resource manifest version")
    for resource in manifest["resources"]:
        source = (ROOT / resource["source"]).resolve()
        target = (destination / resource["destination"]).resolve()
        if (not source.is_relative_to(ROOT / "assets")
                or not target.is_relative_to(destination)):
            raise ValueError("Resource path escapes its declared root")
        source_hash = hashlib.sha256(source.read_bytes()).hexdigest()
        if source_hash != resource["sha256"]:
            raise ValueError(f"Resource checksum mismatch: {source}")
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
        target_hash = hashlib.sha256(target.read_bytes()).hexdigest()
        if target_hash != resource["sha256"]:
            raise ValueError(f"Staged resource checksum mismatch: {target}")
    print(f"Resources staged and verified: {destination}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    stage(parser.parse_args().destination)
