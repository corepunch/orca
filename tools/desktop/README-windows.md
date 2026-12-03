# Orca Chat for Windows 11

This build runs Orca Chat in the Windows Subsystem for Linux (WSL 2 with WSLg).
The app opens in its own window on your Windows desktop.

1. Open PowerShell as administrator and run `wsl --install -d Ubuntu-22.04`.
   Restart Windows if prompted, then open Ubuntu and complete its user setup.
2. Extract this ZIP and double-click **Orca Chat.cmd**. On the first run the
   launcher may ask for your Ubuntu password to install the Linux runtime
   libraries. The application files are extracted into your Ubuntu user folder.
3. Sign in with email and password. Run the same launcher from the extracted
   folder whenever you want to open Chat again.

If WSL is installed and the app reports that there is no graphical session,
run `wsl --update` in PowerShell, then `wsl --shutdown` and launch it again.
