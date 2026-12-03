# Orca Chat for Linux

Extract the archive and run `./orca-chat` inside the extracted folder.
Keep its `apps` and `build` folders together with the launcher.

The x86-64 build uses X11, including XWayland on Wayland desktops. It requires a
desktop session with OpenGL and the system curl, EGL, GL and X11 libraries.
On Ubuntu 22.04 you can install the runtime dependencies with:

```sh
sudo apt install libcurl4 libegl1 libgl1 libx11-6 libgl1-mesa-dri
```

On Ubuntu 24.04 the curl package is called `libcurl4t64`. Sign in with email and
password. The Linux client does not currently have browser sign-in, persistent
secure session storage or native push notifications.
