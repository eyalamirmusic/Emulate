include(CPM)

# Nothing here has a web UI, so no WebView (no WKWebView or WebView2, and no
# WebKit probe on Linux). EXCLUDE_FROM_ALL builds only the eacp targets this
# project links.
#
# -DCPM_eacp_SOURCE=<path> uses a local checkout.
CPMAddPackage(
        NAME eacp
        GITHUB_REPOSITORY eyalamirmusic/eacp
        GIT_TAG develop
        EXCLUDE_FROM_ALL YES
        OPTIONS
        "EACP_BUILD_WEBVIEW OFF")
