#!/usr/bin/env python3
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
from collections import Counter
from dataclasses import dataclass
from pathlib import Path


ASSET_DB_PATTERN = re.compile(r"\['(\d+)',\s*'([^']+)'\]")
UPDATED_DIR_PATTERN = re.compile(r"files-assets-(\d+)-1$")
ALLOWED_TYPES = {".png": "png", ".jpg": "jpg", ".mp3": "mp3"}


@dataclass(frozen=True)
class AssetEntry:
    folder: str
    filename: str
    type: str
    source_kind: str
    source_path: Path

    @property
    def asset_id(self) -> str:
        return f"{self.type}_{self.folder}_{self.filename}"

    @property
    def deploy_relative_path(self) -> str:
        return f"Resource Swapper/files/assets/{self.folder}/1/{self.filename}"

    @property
    def base_relative_path(self) -> str:
        return f"files/assets/{self.folder}/1/{self.filename}"


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Generate the Venge Mod Manager runtime catalog.")
    parser.add_argument("--source-root", required=True)
    parser.add_argument("--runtime-root", required=True)
    return parser.parse_args()


def load_asset_db(asset_db_path: Path) -> list[tuple[str, str]]:
    text = asset_db_path.read_text(encoding="utf-8")
    return ASSET_DB_PATTERN.findall(text)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def copy_if_changed(source: Path, destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.exists():
        if source.stat().st_size == destination.stat().st_size and sha256(source) == sha256(destination):
            return
    shutil.copy2(source, destination)


def build_catalog(source_root: Path, runtime_root: Path) -> None:
    website_root = source_root / "WEBSITE CODE"
    updated_root = source_root / "Updated Assets"
    asset_db_path = website_root / "asset-db.js"
    mod_assets_root = website_root / "mod-assets"

    runtime_assets_base = runtime_root / "assets" / "base"
    runtime_embedded_textures = runtime_root / "embedded" / "base_textures"
    runtime_data = runtime_root / "data"
    runtime_assets_base.mkdir(parents=True, exist_ok=True)
    runtime_embedded_textures.mkdir(parents=True, exist_ok=True)
    runtime_data.mkdir(parents=True, exist_ok=True)

    db_pairs = load_asset_db(asset_db_path)

    mod_assets_by_name: dict[str, Path] = {}
    for asset_file in mod_assets_root.rglob("*"):
        if asset_file.is_file():
            mod_assets_by_name.setdefault(asset_file.name, asset_file)

    updated_pairs: dict[tuple[str, str], Path] = {}
    updated_non_v1: list[dict[str, str]] = []
    updated_unparsed: list[str] = []
    for asset_file in updated_root.rglob("*"):
        if not asset_file.is_file():
            continue
        match = UPDATED_DIR_PATTERN.search(asset_file.parent.name)
        if not match:
            updated_unparsed.append(str(asset_file.relative_to(source_root)))
            continue

        folder = match.group(1)
        suffix = asset_file.suffix.lower()
        if suffix in ALLOWED_TYPES:
            updated_pairs[(folder, asset_file.name)] = asset_file
        else:
            updated_non_v1.append(
                {
                    "folder": folder,
                    "filename": asset_file.name,
                    "path": str(asset_file.relative_to(source_root)).replace("\\", "/"),
                }
            )

    all_pairs = set(db_pairs) | set(updated_pairs.keys())

    missing_website_sources: list[dict[str, str]] = []
    website_only_pairs: set[tuple[str, str]] = set()
    entries: list[AssetEntry] = []

    for folder, filename in sorted(all_pairs):
        suffix = Path(filename).suffix.lower()
        if suffix not in ALLOWED_TYPES:
            continue

        source_path: Path | None = None
        source_kind = ""

        website_source = mod_assets_by_name.get(filename)
        updated_source = updated_pairs.get((folder, filename))

        if website_source is not None:
            source_path = website_source
            source_kind = "website"
        elif updated_source is not None:
            source_path = updated_source
            source_kind = "updated"

        if source_path is None:
            missing_website_sources.append({"folder": folder, "filename": filename})
            continue

        if (folder, filename) in db_pairs and updated_source is None:
            website_only_pairs.add((folder, filename))

        entry = AssetEntry(
            folder=folder,
            filename=filename,
            type=ALLOWED_TYPES[suffix],
            source_kind=source_kind,
            source_path=source_path,
        )
        entries.append(entry)

    duplicate_filenames = [
        {"filename": name, "count": count}
        for name, count in Counter(entry.filename for entry in entries).items()
        if count > 1
    ]
    duplicate_filenames.sort(key=lambda item: (-item["count"], item["filename"]))

    expected_audio_destinations: set[Path] = set()
    expected_texture_destinations: set[Path] = set()
    catalog = []
    for entry in entries:
        destination_root = runtime_assets_base if entry.type == "mp3" else runtime_embedded_textures
        destination = destination_root / entry.base_relative_path
        copy_if_changed(entry.source_path, destination)
        if entry.type == "mp3":
            expected_audio_destinations.add(destination.resolve())
        else:
            expected_texture_destinations.add(destination.resolve())
        catalog.append(
            {
                "id": entry.asset_id,
                "folder": entry.folder,
                "filename": entry.filename,
                "type": entry.type,
                "deployRelativePath": entry.deploy_relative_path.replace("\\", "/"),
                "baseSourcePath": entry.base_relative_path.replace("\\", "/"),
                "sourceKind": entry.source_kind,
            }
        )

    updated_only_entries = [
        {
            "folder": folder,
            "filename": filename,
            "path": str(path.relative_to(source_root)).replace("\\", "/"),
        }
        for (folder, filename), path in sorted(updated_pairs.items())
        if (folder, filename) not in db_pairs and path.suffix.lower() in ALLOWED_TYPES
    ]

    catalog.sort(key=lambda item: (item["type"], item["filename"].lower(), item["folder"]))

    summary = {
        "assetCount": len(catalog),
        "websiteAssetDbEntries": len(db_pairs),
        "updatedV1Pairs": len(updated_pairs),
        "updatedOnlyEntries": len(updated_only_entries),
        "missingWebsiteSources": len(missing_website_sources),
        "duplicateFilenamesAcrossDeployEntries": len(duplicate_filenames),
        "updatedNonV1Assets": len(updated_non_v1),
        "updatedUnparsedFiles": len(updated_unparsed),
        "websiteOnlyPairs": len(website_only_pairs),
    }

    (runtime_data / "catalog.json").write_text(json.dumps(catalog, indent=2), encoding="utf-8")
    (runtime_data / "catalog_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    (runtime_data / "missing_source_report.json").write_text(json.dumps(missing_website_sources, indent=2), encoding="utf-8")
    (runtime_data / "updated_only_entries.json").write_text(json.dumps(updated_only_entries, indent=2), encoding="utf-8")
    (runtime_data / "duplicate_filenames_report.json").write_text(json.dumps(duplicate_filenames, indent=2), encoding="utf-8")
    (runtime_data / "updated_non_v1_assets.json").write_text(json.dumps(updated_non_v1, indent=2), encoding="utf-8")
    (runtime_data / "updated_unparsed_files.json").write_text(json.dumps(updated_unparsed, indent=2), encoding="utf-8")

    summary_lines = [
        "Venge Mod Manager Catalog Summary",
        f"Asset count: {summary['assetCount']}",
        f"Website asset-db entries: {summary['websiteAssetDbEntries']}",
        f"Updated v1 pairs: {summary['updatedV1Pairs']}",
        f"Updated-only entries: {summary['updatedOnlyEntries']}",
        f"Missing source entries: {summary['missingWebsiteSources']}",
        f"Duplicate filenames across deploy entries: {summary['duplicateFilenamesAcrossDeployEntries']}",
        f"Updated non-v1 assets discovered: {summary['updatedNonV1Assets']}",
        f"Updated unparsed files: {summary['updatedUnparsedFiles']}",
        f"Website-only deploy pairs: {summary['websiteOnlyPairs']}",
    ]
    (runtime_data / "catalog_summary.txt").write_text("\n".join(summary_lines) + "\n", encoding="utf-8")

    for existing in runtime_assets_base.rglob("*"):
        if not existing.is_file():
            continue
        suffix = existing.suffix.lower()
        if suffix in {".png", ".jpg"}:
            existing.unlink()
            continue
        if suffix == ".mp3" and existing.resolve() not in expected_audio_destinations:
            existing.unlink()

    for existing in runtime_embedded_textures.rglob("*"):
        if not existing.is_file():
            continue
        if existing.suffix.lower() not in {".png", ".jpg"}:
            existing.unlink()
            continue
        if existing.resolve() not in expected_texture_destinations:
            existing.unlink()


def main() -> None:
    args = parse_args()
    build_catalog(Path(args.source_root), Path(args.runtime_root))


if __name__ == "__main__":
    main()
