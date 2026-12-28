#!/bin/sh
# Restores resources/catalog/covers.pack and covers.idx from the last commit that
# still has them (0b3ce64), then checks their SHA-256 sums. Afterwards run
# `make assets/covers.pack` to rebuild the package's cover archive.
set -eu
cd "$(dirname "$0")/.."
SOURCE=0b3ce647cf5457aa5f8eaaa624886da0a636b251
PACK_SHA256=05ed1cb27e3e2250be6fc9b5bbef1568390f15341472d233090af1cec5f5c4c2
INDEX_SHA256=7bda8fac8d28afe24338098b47c30f405b5fc1436367c98095c7dd9aab19da39
mkdir -p resources/catalog
git show "$SOURCE:resources/catalog/covers.pack" > resources/catalog/covers.pack
git show "$SOURCE:resources/catalog/covers.idx" > resources/catalog/covers.idx
printf '%s  %s\n%s  %s\n' "$PACK_SHA256" resources/catalog/covers.pack \
    "$INDEX_SHA256" resources/catalog/covers.idx | sha256sum -c
echo "Restored. Now run: make assets/covers.pack"
