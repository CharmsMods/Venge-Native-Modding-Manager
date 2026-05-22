# Venge Mod Manager Architecture

## Runtime layout
- `assets/base/`: normalized base asset tree generated from the website catalog and updated asset drop
- `assets/mods/`: imported mods and direct replacement variants stored in normalized client deploy layout
- `data/`: catalog, manifests, active profile, hash cache, deployment record, and reports

## Asset identity
- Each asset is identified by `{folder, filename, type}`
- The deploy path is always `Resource Swapper/files/assets/{folder}/1/{filename}`
- Duplicate filenames across different folder ids remain distinct catalog entries

## Deployment model
- Base assets are reference material only and are not deployed as overrides
- The active profile only deploys non-base selected variants
- Unknown files in the user client folder are never deleted during normal apply
