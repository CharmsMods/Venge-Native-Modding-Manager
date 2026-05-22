# Deployment Rules

## Fixed target
- The v1 deploy target is `%USERPROFILE%\Documents\Venge Client`
- The app intentionally does not target a OneDrive documents path

## Safe apply behavior
- Only assets whose active source is a mod variant are deployed
- Base selections are treated as "no override"
- The app compares the active profile, the last deployment record, and the current client folder before writing
- Only new or changed files are copied
- Only files previously deployed by the app are removed during a normal apply
- Unknown files already in the client folder are preserved

## Full clean/reset
- Removes only the files tracked in the last deployment record
- Clears the app's deployed-file record afterward

## Fingerprinting
- Each tracked file uses path, size, modified time, and SHA-256 content hash
- Hashes are cached and only recalculated when size or timestamp changes
