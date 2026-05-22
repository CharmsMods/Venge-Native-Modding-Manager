#!/usr/bin/env python3
from __future__ import annotations

import argparse
import json
from pathlib import Path


PACKER_VERSION = 1


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Build an embedded Venge base texture pack.")
    parser.add_argument("--runtime-root", required=True)
    parser.add_argument("--output-dir", required=True)
    return parser.parse_args()


def load_catalog(path: Path) -> list[dict]:
    return json.loads(path.read_text(encoding="utf-8"))


def build_state(entries: list[dict], embedded_root: Path) -> dict:
    files = []
    for entry in sorted(entries, key=lambda item: item["id"]):
        if entry["type"] not in {"png", "jpg"}:
            continue

        source_path = embedded_root / entry["baseSourcePath"]
        if not source_path.exists():
            continue

        stat = source_path.stat()
        files.append(
            {
                "assetId": entry["id"],
                "baseSourcePath": entry["baseSourcePath"],
                "type": entry["type"],
                "size": stat.st_size,
                "mtimeNs": stat.st_mtime_ns,
            }
        )

    return {
        "packerVersion": PACKER_VERSION,
        "fileCount": len(files),
        "files": files,
    }


def write_if_changed(path: Path, content: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists() and path.read_bytes() == content:
        return
    path.write_bytes(content)


def main() -> None:
    args = parse_args()
    runtime_root = Path(args.runtime_root)
    output_dir = Path(args.output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    catalog = load_catalog(runtime_root / "data" / "catalog.json")
    embedded_root = runtime_root / "embedded" / "base_textures"

    pack_path = output_dir / "base_textures.pack"
    index_path = output_dir / "base_textures.index.json"
    state_path = output_dir / "base_textures.state.json"

    state = build_state(catalog, embedded_root)
    if state_path.exists() and pack_path.exists() and index_path.exists():
        previous = json.loads(state_path.read_text(encoding="utf-8"))
        if previous == state:
            print("Embedded texture pack unchanged; skipping rebuild.")
            return

    pack_bytes = bytearray()
    index_entries: list[dict] = []
    for item in state["files"]:
        source_path = embedded_root / item["baseSourcePath"]
        data = source_path.read_bytes()
        offset = len(pack_bytes)
        pack_bytes.extend(data)
        index_entries.append(
            {
                "assetId": item["assetId"],
                "offset": offset,
                "size": len(data),
                "type": item["type"],
            }
        )

    index_payload = {
        "packerVersion": PACKER_VERSION,
        "entryCount": len(index_entries),
        "entries": index_entries,
    }

    write_if_changed(pack_path, bytes(pack_bytes))
    write_if_changed(index_path, json.dumps(index_payload, indent=2).encode("utf-8"))
    write_if_changed(state_path, json.dumps(state, indent=2).encode("utf-8"))
    print(f"Built embedded texture pack with {len(index_entries)} textures.")


if __name__ == "__main__":
    main()
