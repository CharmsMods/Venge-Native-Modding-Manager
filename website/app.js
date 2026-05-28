(function bootstrapDownloadPage() {
  const config = window.VENGE_SITE_CONFIG || {};

  // Track cursor position for the dynamic background reveal
  window.addEventListener("mousemove", (e) => {
    document.body.style.setProperty("--mouse-x", `${e.clientX}px`);
    document.body.style.setProperty("--mouse-y", `${e.clientY}px`);
  });

  const title = document.getElementById("release-title");
  const description = document.getElementById("release-description");
  const deliveryValue = document.getElementById("delivery-value");
  const assetValue = document.getElementById("asset-value");
  const statusMessage = document.getElementById("status-message");
  const downloadButton = document.getElementById("download-button");
  const downloadLabel = downloadButton?.querySelector(".download-button__label");
  const downloadCaption = document.querySelector(".download-caption");

  // Initial fallbacks
  if (title) title.textContent = "Checking releases...";
  if (description) description.textContent = config.fallbackDescription || "Connecting to GitHub...";
  if (deliveryValue) deliveryValue.textContent = config.releaseBackend || "GitHub Releases";
  if (assetValue) assetValue.textContent = config.assetFileName || "VengeModManager.exe";
  if (downloadLabel) downloadLabel.textContent = "Download";
  if (downloadCaption) downloadCaption.textContent = "mod editor";
  if (statusMessage) statusMessage.textContent = "Connecting...";

  if (!config.githubRepo) {
    showError("No repository configured.");
    return;
  }

  // Fetch the latest release from GitHub
  fetch(`https://api.github.com/repos/${config.githubRepo}/releases/latest`)
    .then((response) => {
      if (!response.ok) {
        throw new Error(`GitHub API returned status ${response.status}`);
      }
      return response.json();
    })
    .then((release) => {
      if (!release || !release.assets) {
        throw new Error("No assets found in release.");
      }

      // Find the specific asset matching the filename, fallback to any asset ending with .exe
      let targetAsset = release.assets.find(
        (asset) => asset.name.toLowerCase() === (config.assetFileName || "").toLowerCase()
      );

      if (!targetAsset) {
        targetAsset = release.assets.find(
          (asset) => asset.name.toLowerCase().endsWith(".exe")
        );
      }

      if (!targetAsset) {
        throw new Error(`No executable asset found in latest release.`);
      }

      // Enable and wire the button
      if (downloadButton) {
        downloadButton.href = targetAsset.browser_download_url;
        downloadButton.classList.remove("is-disabled");
        downloadButton.removeAttribute("aria-disabled");
        downloadButton.setAttribute("download", targetAsset.name);
      }

      // Populate UI with release info
      if (title) title.textContent = release.name || release.tag_name;
      
      if (description) {
        // Use release description or fall back to repository text
        description.textContent = release.body 
          ? release.body.trim().split("\n")[0] // Just first line to keep it clean
          : config.fallbackDescription;
      }

      // Display formatted asset size (e.g. "191.8 MB")
      if (assetValue) {
        const sizeInMb = (targetAsset.size / (1024 * 1024)).toFixed(1);
        assetValue.textContent = `${targetAsset.name} (${sizeInMb} MB)`;
      }

      if (statusMessage) {
        statusMessage.textContent = "Latest build ready.";
      }
    })
    .catch((error) => {
      console.error("Error loading release:", error);
      showError(config.emptyStateMessage || "No public release found.");
    });

  function showError(msg) {
    if (title) title.textContent = "Release Pending";
    if (description) description.textContent = config.fallbackDescription;
    if (statusMessage) statusMessage.textContent = msg;
    if (downloadButton) {
      downloadButton.classList.add("is-disabled");
      downloadButton.setAttribute("aria-disabled", "true");
      downloadButton.href = "#";
    }
  }
})();
