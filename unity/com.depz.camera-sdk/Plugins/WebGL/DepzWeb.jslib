// SPDX-License-Identifier: Apache-2.0
// C#'s way to the web SDK (DepzCameraSdk/depz-unity.js beside the build, from web/bridge.ts). Nothing is decided here.
mergeInto(LibraryManager.library, {
  $depzWeb: { asked: [], sdk: null },

  // `folder`: where the web SDK's files are; `tell`: void (int id, utf8 what, utf8 json)
  depz_unity_start__deps: ["$depzWeb"],
  depz_unity_start: function (folder, tell) {
    var text = function (s) { var n = lengthBytesUTF8(s) + 1, p = _malloc(n); stringToUTF8(s, p, n); return p; };
    var give = function (id, what, json) {
      var w = text(what), j = text(json);
      try { {{{ makeDynCall("viii", "tell") }}}(id, w, j); } finally { _free(w); _free(j); }
    };
    var ready = function () {
      depzWeb.sdk = globalThis.depzUnity;
      depzWeb.sdk.start(give);
      depzWeb.asked.splice(0).forEach(function (a) { depzWeb.sdk.ask(a[0], a[1], a[2]); });
    };
    if (globalThis.depzUnity) { ready(); return; }
    globalThis.addEventListener("depz-unity", ready, { once: true });
    var script = document.createElement("script");
    script.type = "module";
    script.src = new URL(UTF8ToString(folder) + "/depz-unity.js", document.baseURI).href;
    script.onerror = function () { // for every call, now and later
      var fail = function (a) { setTimeout(function () { give(a[0], "missing", script.src); }, 0); };
      depzWeb.asked.splice(0).forEach(fail);
      depzWeb.asked.push = function (a) { fail(a); return 0; };
    };
    document.head.appendChild(script);
  },

  depz_unity_ask__deps: ["$depzWeb"],
  depz_unity_ask: function (id, name, json) {
    var a = [id, UTF8ToString(name), UTF8ToString(json)];
    if (depzWeb.sdk) depzWeb.sdk.ask(a[0], a[1], a[2]);
    else depzWeb.asked.push(a);
  },

  depz_unity_close__deps: ["$depzWeb"],
  depz_unity_close: function (id) {
    if (depzWeb.sdk) depzWeb.sdk.close(id);
  },

  depz_unity_upload__deps: ["$depzWeb"],
  depz_unity_upload: function (id, image, texture) {
    return depzWeb.sdk.upload(id, image, GLctx, GL.textures[texture]) ? 1 : 0;
  },

  depz_unity_copy__deps: ["$depzWeb"],
  depz_unity_copy: function (id, image, to, bytes) {
    return depzWeb.sdk.copy(id, image, HEAPU8.subarray(to, to + bytes));
  },
});
