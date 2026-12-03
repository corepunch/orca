#!/usr/bin/env bash
set -euo pipefail

if [[ -z "${DISPLAY:-}" ]]; then
    echo 'Orca Chat requires a graphical WSL session. See README.md.' >&2
    exit 1
fi

cd -- "$(dirname -- "$0")"
archive=orca-chat-linux-x86_64.tar.gz
checksum=$(sha256sum "$archive")
data_dir="${XDG_DATA_HOME:-$HOME/.local/share}/orca-chat"
install_dir="$data_dir/${checksum%% *}"
if [[ ! -x "$install_dir/orca-chat" ]]; then
    mkdir -p -- "$data_dir"
    staging=$(mktemp -d "$data_dir/.install-XXXXXXXX")
    trap 'rm -rf -- "$staging"' EXIT
    tar -xzf "$archive" -C "$staging"
    if ! mv -T -- "$staging/orca-chat" "$install_dir"; then
        test -x "$install_dir/orca-chat"
    fi
fi

if ! ldd "$install_dir/build/bin/orca" "$install_dir/build/lib/liborca.so" \
    "$install_dir/build/lib/libplatform.so" | awk '/not found/ { missing = 1 } END { exit missing }'; then
    echo 'Installing the Ubuntu libraries required by Orca Chat.'
    sudo apt-get update
    sudo apt-get install libcurl4 libegl1 libgl1 libx11-6 libgl1-mesa-dri
fi
exec "$install_dir/orca-chat"
