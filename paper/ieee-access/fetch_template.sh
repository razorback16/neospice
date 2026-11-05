#!/bin/sh
# Install the IEEE Access LaTeX template files next to main.tex.
#
# The template's class, style, font and logo files are IEEE's (the fonts are
# Adobe-copyrighted), so they are not redistributed in this repository.
# Download the official template zip yourself from
#   https://ieeeaccess.ieee.org/authors/preparing-your-article/
# (the link is behind a browser check), then run:
#   paper/ieee-access/fetch_template.sh /path/to/ACCESS_latex_template_20260513-1-1.zip
set -eu

EXPECTED_SHA256=60c7efc9db8ac9e8bdb31c550ad4e03cb6f258a878ececc0bc690b6203e45a67
ZIP=${1:?usage: fetch_template.sh /path/to/ACCESS_latex_template_20260513-1-1.zip}
DEST=$(cd "$(dirname "$0")" && pwd)

actual=$(sha256sum "$ZIP" | cut -d' ' -f1)
if [ "$actual" != "$EXPECTED_SHA256" ]; then
    echo "SHA-256 mismatch: expected $EXPECTED_SHA256, got $actual" >&2
    echo "This manuscript was prepared with the 2026-05-13 template." >&2
    exit 1
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
unzip -q "$ZIP" -d "$tmp"
src=$(find "$tmp" -name ieeeaccess.cls -exec dirname {} \; | head -n 1)
[ -n "$src" ] || { echo "ieeeaccess.cls not found in $ZIP" >&2; exit 1; }

# Only the class, style, font and logo files; not the sample article,
# figures or author photos.
for f in "$src"/ieeeaccess.cls "$src"/IEEEtran.cls "$src"/IEEEtran.bst \
         "$src"/spotcolor.sty "$src"/*.fd "$src"/*.map "$src"/*.pfb \
         "$src"/*.tfm "$src"/logo.png "$src"/notaglinelogo.png "$src"/bullet.png; do
    cp "$f" "$DEST/"
done
echo "Installed IEEE Access template files into $DEST"
