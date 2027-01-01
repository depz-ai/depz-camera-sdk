# Copyright 2026 DEPZ
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

"""
Press Ctrl+C on `camera_node` while it downloads its depth model.

The model comes from a server of this test (DEPZ_MODEL_INDEX) that sends a first part and then
nothing more, so the node can only end because it was told to. The model needs an engine that runs
it; where the SDK has none (no engine pack is installed) the test is left out, saying so.

    python3 test/test_stop_download.py CAMERA_NODE      # CTest runs it as stop_download
"""

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
import signal
import subprocess
import sys
import tempfile
import threading
import time

ENGINES = ('onnx-cpu', 'openvino-cpu', 'mnn')
SKIPPED = 77


def stop_during_download(camera_node: str, engine: str) -> tuple[bool, int, float, str]:
    """Return (a download began, exit code, seconds from the signal to the end, stderr)."""
    asked, over = threading.Event(), threading.Event()

    class NeverEnds(BaseHTTPRequestHandler):

        def do_GET(self):
            self.send_response(200)
            self.send_header('Content-Length', '100000000')
            self.end_headers()
            self.wfile.write(b'x' * 65536)
            self.wfile.flush()
            asked.set()
            over.wait(60)

        def log_message(self, *_):
            pass

    server = ThreadingHTTPServer(('127.0.0.1', 0), NeverEnds)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with tempfile.TemporaryDirectory() as home, tempfile.TemporaryFile('w+') as said:
        node = subprocess.Popen(
            [camera_node, '--ros-args', '-p', 'depth_model:=lite-any-stereo',
             '-p', 'depth_variant:=v2-s-640x384', '-p', f'depth_engine:={engine}'],
            env=dict(os.environ, XDG_CACHE_HOME=home, DEPZ_TEST_NO_DEVICES='1',
                     DEPZ_MODEL_INDEX=f'http://127.0.0.1:{server.server_address[1]}'),
            stdout=subprocess.DEVNULL, stderr=said, text=True)
        try:
            until = time.monotonic() + 30
            while not asked.wait(0.1) and node.poll() is None and time.monotonic() < until:
                pass
            began = asked.is_set()
            if began:
                time.sleep(2)  # the log gets its line once the download has gone on for a second
            told = time.monotonic()
            if node.poll() is None:
                node.send_signal(signal.SIGINT)
            try:
                code = node.wait(10)
            except subprocess.TimeoutExpired:
                code = -1
            took = time.monotonic() - told
        finally:
            node.kill()
            node.wait()
            over.set()
            server.shutdown()
            server.server_close()
        said.seek(0)
        return began, code, took, said.read()


def main() -> int:
    """Try the engines in turn: the first that gets as far as the download is the test."""
    for engine in ENGINES:
        began, code, took, said = stop_during_download(sys.argv[1], engine)
        if not began:
            print(f'{engine}: no download ({said.strip().splitlines()[-1:]})')
            continue
        print(f'{engine}: exit code {code} after {took:.1f} s')
        if (code != 0 or 'stopped before the depth model was ready' not in said or
                'depth: downloading ' not in said):
            print(said)
            return 1
        return 0
    print('no engine here runs the model: left out')
    return SKIPPED


if __name__ == '__main__':
    sys.exit(main())
