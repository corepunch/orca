const packages = {
  android: ["orca-chat-android.apk", "orca-chat-android-preview.apk"],
  windows: ["orca-chat-windows-x86_64.zip"],
  linux: ["orca-chat-linux-x86_64.tar.gz"],
  macos: ["orca-chat-macos-arm64.zip"]
};

async function showDownloads() {
  const response = await fetch("https://api.github.com/repos/corepunch/orca/releases?per_page=30");
  if (!response.ok) return;
  const releases = (await response.json()).filter(release => !release.draft && /^chat-v\d+\.\d+\.\d+$/.test(release.tag_name));
  if (!releases.length) return;
  const release = releases.sort((a, b) => b.tag_name.localeCompare(a.tag_name, "en", { numeric: true }))[0];
  const assets = new Map(release.assets.filter(asset => asset.state === "uploaded")
    .map(asset => [asset.name, asset.browser_download_url]));
  for (const [platform, alternatives] of Object.entries(packages)) {
    const name = alternatives.find(candidate => assets.has(candidate));
    if (name) document.querySelector(`[data-platform="${platform}"]`).href = assets.get(name);
  }
  if (assets.has("orca-chat-android.apk")) {
    document.querySelector('[data-detail="android"]').textContent = "APK · Android 8.0 or later";
    document.querySelector("#download-note").hidden = true;
  }
}

showDownloads().catch(() => {
  // The checked-in release links still work when the API is unavailable.
});
