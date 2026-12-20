#!/bin/sh
# Downloads Microsoft's WebView2 SDK headers (NuGet package Microsoft.Web.WebView2) into ./webview2.
# Used by compat/ff_api_web.h; the port's implementation is compat/src/web_webview2.{cpp,mm}.
# License: the package's LICENSE.txt (BSD-3-Clause style, (C) Microsoft) - copied next to the headers.
set -eu
cd "$(dirname "$0")"
V=1.0.4402.50
SHA=ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b
[ -f webview2/WebView2.h ] && grep -q "$V" webview2/VERSION 2>/dev/null && { echo "webview2 $V already present"; exit 0; }
mkdir -p webview2-dl
PKG="webview2-dl/microsoft.web.webview2.$V.nupkg"
[ -f "$PKG" ] || curl -fsSL -o "$PKG" "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$V/microsoft.web.webview2.$V.nupkg"
got=$(shasum -a 256 "$PKG" | cut -d' ' -f1)
[ "$got" = "$SHA" ] || { echo "checksum mismatch for $PKG: $got" >&2; rm -f "$PKG"; exit 1; }
rm -rf webview2 && mkdir webview2
unzip -q -j "$PKG" build/native/include/WebView2.h build/native/include/WebView2EnvironmentOptions.h LICENSE.txt -d webview2
# WebView2.h includes these Windows SDK headers; the port declares what they would (compat/ff_api_web.h).
for h in objidl.h EventToken.h; do echo "// $h: declared by compat/ff_api_web.h" > "webview2/$h"; done
echo "$V" > webview2/VERSION
echo "webview2 $V unpacked"
