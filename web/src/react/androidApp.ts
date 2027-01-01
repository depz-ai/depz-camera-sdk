// SPDX-License-Identifier: Apache-2.0
/** The link that opens the installed DEPZ Camera Viewer app; the browser goes to [installPage] when no installed
 * app takes it (none, or one older than 0.8.1). The app's side: the intent filter of its manifest.
 * https://developer.chrome.com/docs/android/intents */
export const androidAppLink = (installPage: string, page: string = document.baseURI): string =>
  `intent://open#Intent;scheme=depz-viewer;package=ai.depz.viewer;S.browser_fallback_url=${encodeURIComponent(new URL(installPage, page).href)};end`;
