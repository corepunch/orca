const packages = {
  android: [
    ["orca-chat-android.apk", "Download APK"],
    ["orca-chat-android-preview.apk", "Download preview APK", "Android preview · separate install"]
  ],
  macos: [["orca-chat-macos-arm64.zip", "Download ZIP"]],
  windows: [["orca-chat-windows-x86_64.zip", "Download ZIP", "Windows 11 x86-64 · requires WSLg"]],
  linux: [["orca-chat-linux-x86_64.tar.gz", "Download tar.gz"]]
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
    const link = document.querySelector(`[data-platform="${platform}"]`);
    link.href = release.html_url;
    for (const [name, label, detail] of alternatives) {
      if (!assets.has(name)) continue;
      link.href = assets.get(name);
      link.textContent = label;
      if (detail) document.querySelector(`[data-detail="${platform}"]`).textContent = detail;
      break;
    }
  }
  const note = document.querySelector("#download-note");
  const notes = [];
  if (assets.has("orca-chat-android-preview.apk") && !assets.has("orca-chat-android.apk")) {
    notes.push("The Android preview installs separately from the future Google Play app.");
  }
  note.textContent = notes.join(" ");
}

showDownloads().catch(() => {
  // The release index links remain usable when the API is unavailable.
});
