#!/bin/sh
# Packs a built tree as a release: package-release.sh BUILD_DIR OUT_DIR [NOTES_FILE]
# Writes OUT_DIR/stellar-<version>-<platform>.tar.gz and OUT_DIR/manifest.json. Signing them is the
# release workflow's part (ssh-keygen -Y sign -n stellar-release).
set -eu

build=$1
out=$2
notes=${3:-}

version=$("$build/stellar-ide" --version | sed -n 's/^Stellar \([0-9][0-9.]*\).*/\1/p')
case "$(uname -s)-$(uname -m)" in
    Linux-x86_64) platform=linux-x86_64 ;;
    Linux-aarch64) platform=linux-aarch64 ;;
    Darwin-arm64) platform=macos-arm64 ;;
    Darwin-x86_64) platform=macos-x86_64 ;;
    *) echo "package-release: no release is built for $(uname -s) $(uname -m)" >&2; exit 1 ;;
esac
name="stellar-$version-$platform"

mkdir -p "$out"
rm -rf "${out:?}/$name"
cmake --install "$build" --prefix "$out/$name" > /dev/null
echo "$version" > "$out/$name/VERSION"
tar -czf "$out/$name.tar.gz" -C "$out" "$name"
rm -rf "${out:?}/$name"

python3 - "$version" "$platform" "$notes" > "$out/manifest.json" <<'EOF'
import json, sys
version, platform, notes = sys.argv[1:4]
text = open(notes, encoding="utf-8").read().strip() if notes else ""
json.dump({"version": version, "notes": text, "platforms": [platform]}, sys.stdout, indent=2)
print()
EOF
echo "$out/$name.tar.gz"
