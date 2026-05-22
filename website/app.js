(function bootstrapDownloadPage() {
  const config = window.VENGE_SITE_CONFIG || {};

  const title = document.getElementById("release-title");
  const description = document.getElementById("release-description");
  const deliveryValue = document.getElementById("delivery-value");
  const assetValue = document.getElementById("asset-value");
  const statusMessage = document.getElementById("status-message");
  const downloadButton = document.getElementById("download-button");
  const downloadLabel = downloadButton?.querySelector(".download-button__label");
  const downloadCaption = document.querySelector(".download-caption");

  if (title) {
    title.textContent = config.latestVersionLabel || "Release Pending";
  }

  if (description) {
    description.textContent =
      config.description ||
      "When a release is ready, add the GitHub Releases asset URL to this site config.";
  }

  if (deliveryValue) {
    deliveryValue.textContent = config.releaseBackend || "GitHub Releases";
  }

  if (assetValue) {
    assetValue.textContent = config.assetFileName || "VengeModManager.exe";
  }

  if (downloadLabel) {
    downloadLabel.textContent = config.downloadLabel || "Download";
  }

  if (downloadCaption) {
    downloadCaption.textContent = config.downloadSubtext || "mod editor";
  }

  if (statusMessage) {
    statusMessage.textContent =
      config.downloadUrl && config.downloadUrl.trim().length > 0
        ? "Ready to download."
        : config.emptyStateMessage || "No public release is linked yet.";
  }

  if (!downloadButton) {
    return;
  }

  const hasDownload =
    typeof config.downloadUrl === "string" && config.downloadUrl.trim().length > 0;

  if (hasDownload) {
    downloadButton.href = config.downloadUrl;
    downloadButton.classList.remove("is-disabled");
    downloadButton.removeAttribute("aria-disabled");
    if (config.assetFileName) {
      downloadButton.setAttribute("download", config.assetFileName);
    }
    return;
  }

  downloadButton.addEventListener("click", (event) => {
    event.preventDefault();
  });
})();
