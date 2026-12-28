# Web pages

The setup pages of both versions. `templates/` has one HTML file per theme, `css/` its styles, and
`js/portal.js` the script they share.

- The ESP-IDF component embeds these files directly.
- The Arduino library uses the copy in `arduino/src/generated/`, which is committed. After a change here,
  regenerate it from the root of the repository and commit the result. CI fails if it is stale.

  ```bash
  uv run --no-project --python 3.13 --with "$(grep '^minify-html==' requirements.txt)" python tools/embed_assets.py
  ```

  Use that version of `minify-html`: others write different output.

## Placeholders

| Placeholder | Replaced with |
| --- | --- |
| `{{TITLE}}` | page title |
| `{{STATUS}}` | status message |
| `{{NETWORKS}}` | list of networks |
| `{{CUSTOM_PARAMETERS}}` | the app's own fields |
| `{{CSS_MODERN}}`, `{{CSS_CLASSIC}}`, `{{CSS_MINIMAL}}` | the styles of that theme |
| `{{JS_PORTAL}}` | `portal.js` |

## What `portal.js` expects

- The elements `#ssid`, `#password`, `#connectForm`, `#status` and `#networks`.
- Optionally `window.flexifiWsPath`, set before the script: the WebSocket path, by default `/ws`. If it is
  empty, the page asks for `/status` over HTTP instead.

A new theme also needs its name in `TemplateManager::isValidTemplate()` of the Arduino library, and in the
component's `CMakeLists.txt` and `portal_http.cpp`.

The pages stay in flash and are sent to phones over a slow link, so keep them small. Many captive-portal
windows are small and have no address bar: test there too.
