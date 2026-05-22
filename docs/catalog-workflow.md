# Catalog Workflow

1. Parse `WEBSITE CODE/asset-db.js` for the known deploy entries.
2. Index `WEBSITE CODE/mod-assets` by filename for the website's working base library.
3. Scan `Updated Assets` for `files-assets-{folder}-1/{filename}` entries.
4. Merge `png/jpg/mp3` deploy pairs into one runtime catalog.
5. Copy normalized base files into `runtime/assets/base/files/assets/{folder}/1/{filename}`.
6. Emit reports under `runtime/data/` for missing sources, updated-only entries, duplicate filenames, and non-v1 asset types.
