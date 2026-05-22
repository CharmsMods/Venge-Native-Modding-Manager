# Website Release Page

This folder contains the static landing page for downloading the Venge desktop mod editor.

## Purpose

- Keep the downloadable `.exe` out of normal Git history.
- Publish release binaries through GitHub Releases instead.
- Point the website button at a release asset only when a build is worth shipping.

## Files

- `index.html`: page markup
- `styles.css`: page styling and button animation
- `app.js`: runtime button/config wiring
- `config.js`: where the release asset URL should be set later
- `background.png`: hero background image
- `Venge-Logo.png`: main brand logo

## When You Are Ready To Ship

1. Create a GitHub Release.
2. Upload the final `VengeModManager.exe` asset to that release.
3. Paste the direct asset URL into `website/config.js` as `downloadUrl`.

Example:

```js
downloadUrl: "https://github.com/OWNER/REPO/releases/download/v0.1.0/VengeModManager.exe"
```

No release is linked yet on purpose.
