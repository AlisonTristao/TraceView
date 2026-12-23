#!/usr/bin/env python3
"""Run TraceView's own updater against a local package, with no window.

    python scripts/run_self_update.py --package <file> -- <TraceView command...>

Serves <file> the way GitHub does (a releases list, the asset and its
SHA256SUMS.txt) on 127.0.0.1, then runs the command with
`--self-update-from <url>` appended (lib/updater/headlessupdate.h). The
advertised version is 999.0.0, so any build sees it as newer. Exits with the
command's own exit code; 0 means the verified package reached the installer.
"""

import argparse
import hashlib
import json
import subprocess
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

VERSION = "999.0.0"


def make_handler(package: Path):
    data = package.read_bytes()
    sums = f"{hashlib.sha256(data).hexdigest()}  {package.name}\n".encode()

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            base = f"http://127.0.0.1:{self.server.server_port}"
            releases = [{
                "tag_name": f"v{VERSION}",
                "html_url": base,
                "body": "update test",
                "prerelease": True,
                "assets": [
                    {"name": package.name, "size": len(data),
                     "browser_download_url": f"{base}/asset"},
                    {"name": "SHA256SUMS.txt", "size": len(sums),
                     "browser_download_url": f"{base}/sums"},
                ],
            }]
            body = {"/releases": json.dumps(releases).encode(),
                    "/asset": data, "/sums": sums}.get(self.path)
            if body is None:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    return Handler


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--package", type=Path, required=True)
    parser.add_argument("command", nargs="+")
    args = parser.parse_args()

    server = ThreadingHTTPServer(("127.0.0.1", 0), make_handler(args.package))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = f"http://127.0.0.1:{server.server_port}/releases"
    try:
        result = subprocess.run([*args.command, "--self-update-from", url], timeout=360)
    except subprocess.TimeoutExpired:
        print("self-update did not finish in 6 minutes", file=sys.stderr)
        return 1
    finally:
        server.shutdown()
    print(f"self-update exit code: {result.returncode}")
    return 0 if result.returncode == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
