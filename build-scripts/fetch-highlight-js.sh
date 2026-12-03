#!/usr/bin/env bash
# Download highlight.js 11 into docs/theme for mdBook. The 10.1.1 that mdBook bundles has no jsonc, powershell or cmd grammar.
set -euo pipefail
cd "$(dirname "$0")/.."
cdn=https://cdn.jsdelivr.net/npm/@highlightjs/cdn-assets@11.12.0
for file in highlight.min.js languages/powershell.min.js languages/dos.min.js languages/vim.min.js; do
  curl -fsSL --retry 3 "$cdn/$file"
  echo
done >docs/theme/highlight.js
# mdBook highlights inline code too. Skip code that holds links (Lua API types): highlight.js 11 would replace them with plain text.
echo 'hljs.highlightBlock = (code) => code.children.length || hljs.highlightElement(code)' >>docs/theme/highlight.js
