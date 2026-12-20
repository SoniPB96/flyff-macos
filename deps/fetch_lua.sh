#!/bin/sh
# Downloads Lua 5.1.5 (API-compatible with the game's Lua 5.1.1 headers) into ./lua-5.1.5.
# Its library sources are listed in ../build/lua.sources and compiled by the Makefile.
set -eu
cd "$(dirname "$0")"
V=5.1.5
SHA=2640fc56a795f29d28ef15e13c34a47e223960b0240e8cb0a82d9b0738695333
[ -d "lua-$V/src" ] && { echo "lua-$V already present"; exit 0; }
mkdir -p lua-dl
curl -fsSL -o "lua-dl/lua-$V.tar.gz" "https://www.lua.org/ftp/lua-$V.tar.gz"
got=$(shasum -a 256 "lua-dl/lua-$V.tar.gz" | cut -d' ' -f1)
[ "$got" = "$SHA" ] || { echo "checksum mismatch for lua-$V.tar.gz: $got" >&2; exit 1; }
tar -xzf "lua-dl/lua-$V.tar.gz"
echo "lua-$V unpacked"
