#!/bin/sh
# Installs the newest release of Stellar for this user. Afterwards Stellar updates itself, and
# `stellar-ide update` does the same from a terminal.
set -eu

fail() { echo "Stellar was not installed: $1" >&2; exit 1; }

# Everything is in a function called on the last line: a download cut short runs nothing.
main() {
    releases=${STELLAR_IDE_RELEASES_URL:-https://github.com/karluiz/stellar-ide/releases}
    # The key releases are signed with. The release workflow writes it here; from a checkout it is read
    # from the file beside this script.
    key=''
    if [ -z "$key" ] && [ -f "$(dirname "$0")/release-key.pub" ]; then key=$(head -n 1 "$(dirname "$0")/release-key.pub"); fi

    [ -n "$key" ] || fail "this script carries no release key"
    case "$(uname -s)-$(uname -m)" in
        Linux-x86_64) platform=linux-x86_64 ;;
        *) fail "there is no release for $(uname -s) $(uname -m) yet; build it from source (CONTRIBUTING.md)" ;;
    esac
    for program in curl tar ssh-keygen; do
        command -v "$program" > /dev/null || fail "$program is not installed"
    done
    case "$releases" in file://*) protocol='=file' ;; *) protocol='=https' ;; esac

    root=${XDG_DATA_HOME:-$HOME/.local/share}/stellar
    mkdir -p "$root/staging" "$root/versions"
    chmod 700 "$root/staging"
    # One update at a time, Stellar's own included.
    if command -v flock > /dev/null; then
        exec 9> "$root/update.lock"
        flock -n 9 || fail "Stellar is being updated right now; try again in a moment"
    fi
    work=$(mktemp -d "$root/staging/XXXXXX")
    trap 'rm -rf "$work"' EXIT

    fetch() { curl -q --fail --silent --show-error --location --proto "$protocol" --proto-redir =https --output "$2" "$1" || fail "could not download $1"; }
    signed() {
        ssh-keygen -Y verify -f "$work/allowed_signers" -I stellar-release -n stellar-release -s "$1.sig" < "$1" > /dev/null 2>&1 ||
            fail "$(basename "$1") is not signed with the release key"
    }
    echo "stellar-release namespaces=\"stellar-release\" $key" > "$work/allowed_signers"

    fetch "$releases/latest/download/manifest.json" "$work/manifest.json"
    fetch "$releases/latest/download/manifest.json.sig" "$work/manifest.json.sig"
    signed "$work/manifest.json"
    version=$(sed -n 's/.*"version": *"\([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\)".*/\1/p' "$work/manifest.json" | head -n 1)
    [ -n "$version" ] || fail "the releases manifest names no version"
    grep -q "\"$platform\"" "$work/manifest.json" || fail "Stellar $version is not built for $platform"
    installed=$(basename "$(readlink "$root/current" 2> /dev/null || true)")
    if [ -n "$installed" ] && [ "$installed" != "$version" ] && [ "$(printf '%s\n%s\n' "$installed" "$version" | sort -V | tail -n 1)" = "$installed" ]; then
        fail "Stellar $installed is installed, which is newer than this release ($version)"
    fi

    name="stellar-$version-$platform"
    if [ "$installed" != "$version" ]; then
        echo "Installing Stellar $version…"
        fetch "$releases/download/v$version/$name.tar.gz" "$work/$name.tar.gz"
        fetch "$releases/download/v$version/$name.tar.gz.sig" "$work/$name.tar.gz.sig"
        signed "$work/$name.tar.gz"
        tar -xzf "$work/$name.tar.gz" -C "$work"
        [ "$(cat "$work/$name/VERSION" 2> /dev/null)" = "$version" ] || fail "the release is not the version it was announced as"
        "$work/$name/bin/stellar-ide" --version > /dev/null 2>&1 ||
            fail "Stellar $version does not start on this computer; it needs SDL2, X11 or Wayland, and a Vulkan driver"

        rm -rf "${root:?}/versions/$version"
        mv "$work/$name" "$root/versions/$version"
        ln -sfn "versions/$version" "$root/current.new"
        mv -T "$root/current.new" "$root/current"
    fi

    bin=$HOME/.local/bin
    share=${XDG_DATA_HOME:-$HOME/.local/share}
    mkdir -p "$bin" "$share/applications" "$share/icons"
    for program in stellar-ide stellar-ide-server stellar-ide-knowledge; do
        ln -sf "$root/current/bin/$program" "$bin/$program"
    done
    # `stellar .` in a terminal; another program's `stellar` stays.
    if [ ! -e "$bin/stellar" ] || [ "$(basename "$(readlink "$bin/stellar" 2> /dev/null)")" = stellar-ide ]; then
        ln -sf "$root/current/bin/stellar-ide" "$bin/stellar"
    fi
    cp -R "$root/current/share/icons/." "$share/icons/"
    sed "s|^Exec=stellar-ide|Exec=$bin/stellar-ide|" "$root/current/share/applications/stellar-ide.desktop" > "$share/applications/stellar-ide.desktop"

    echo "Stellar $version is installed. Start it from the application launcher or with: stellar-ide"
    case ":$PATH:" in *":$bin:"*) ;; *) echo "($bin is not on your PATH yet.)" ;; esac
}

main
