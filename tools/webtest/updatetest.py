"""New versions and the error log: what Pegaso asks the project, and what it writes down.

usage: python -I updatetest.py

A fake releases API on 127.0.0.1:8773 stands in for GitHub; no outside network is used, and
nothing is downloaded or installed: the test instance carries its own settings, so Pegaso says
it cannot update itself and only tells.

  A (pegaso-test)     the answer is an older version: it says it is up to date
  B (pegaso-test-a1)  the answer is a much newer one: it says so and offers the page
  then, by hand, the answer is nonsense: it says what went wrong and writes it down
"""
import json
import os
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import webtest as w  # noqa: E402
import uitest as u  # noqa: E402
import ratetest as r  # noqa: E402

PORT = 8773
MP_PEGASO_UPDATE = 11000
answer = {'tag_name': 'v0.1'}   # what the fake project answers; changed as the test goes


class Releases(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        body = json.dumps(answer).encode('utf-8')
        self.send_response(200)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def instance(folder, port):
    r.make_instance(folder, port, 'PegasoUpdateCheck=1\nUpdateCheckUrl=http://127.0.0.1:%d/latest\n' % PORT)


def error_log(folder):
    path = os.path.join(folder, 'logs', 'Pegaso_Errors.log')
    if not os.path.isfile(path):
        return ''
    return open(path, 'rb').read().decode('utf-8', 'replace')


def boxes(pid):
    """The message boxes of that instance: (handle, title, text)."""
    out = []
    for hwnd, title in u.top_windows(pid):
        if title == 'Pegaso':
            text = ''
            def cb(child, _):
                nonlocal text
                buf = u.ctypes.create_unicode_buffer(1024)
                u.user32.GetWindowTextW(child, buf, 1024)
                if len(buf.value) > len(text):
                    text = buf.value
                return True
            u.user32.EnumChildWindows(hwnd, u.EnumProc(cb), 0)
            out.append((hwnd, title, text))
    return out


def close_boxes(pid, timeout=20):
    """Waits for a message box, says what it said and closes it."""
    said = []
    t0 = time.time()
    while time.time() - t0 < timeout:
        found = boxes(pid)
        if found:
            for hwnd, _, text in found:
                said.append(text)
                u.user32.PostMessageW(hwnd, 0x0010, 0, 0)  # WM_CLOSE
            time.sleep(1)
            return said
        time.sleep(0.5)
    return said


def run(folder, port, what, by_hand=False):
    """Starts an instance with that answer, lets it ask, returns (log, error log, boxes)."""
    global answer
    answer = what
    instance(folder, port)
    proc = r.start(folder)
    said = []
    try:
        hwnd = u.main_window(proc.pid)
        time.sleep(6)                       # the check at startup
        said += close_boxes(proc.pid, 8)
        if by_hand:
            answer = {'nothing': 'to see here'}
            u.user32.PostMessageW(hwnd, u.WM_COMMAND, MP_PEGASO_UPDATE, 0)
            time.sleep(6)
            said += close_boxes(proc.pid, 15)
    finally:
        if not w.close_gracefully(proc, 90):
            proc.kill()
    return r.log_of(folder), error_log(folder), said


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    ok = True
    server = ThreadingHTTPServer(('127.0.0.1', PORT), Releases)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        # ---- an older version: nothing to do, and it does not get in the way -------------
        log, errors, said = run(w.RUN, 4760, {'tag_name': 'v0.1'}, by_hand=True)
        for line in log.splitlines():
            if 'ersi' in line or 'ctualiza' in line or 'pdate' in line:
                print('  LOG ' + line.strip()[:200])
        print('boxes:', said)
        print('error log:', errors.strip()[-300:] or '(empty)')
        up_to_date = 'al día' in log or 'up to date' in log
        # the check by hand got nonsense back: it has to say so, and write it down
        complained = 'no version' in log
        wrote_it_down = 'no version' in errors
        told_the_user = any('actualizaci' in t or 'update' in t for t in said)
        print('said it was up to date: %s, complained: %s, wrote it down: %s, told the user: %s'
              % (up_to_date, complained, wrote_it_down, told_the_user))
        ok &= up_to_date and complained and wrote_it_down and told_the_user

        # ---- a much newer version: it says so, and does not install anything -------------
        log2, _, said2 = run(w.RUN + '-a1', 4780, {'tag_name': 'v99.9'})
        for line in log2.splitlines():
            if 'ersion of Pegaso' in line:
                print('  LOG ' + line.strip()[:200])
        print('boxes:', said2)
        found = 'A new version of Pegaso is available: v99.9' in log2
        said_cannot = any('instalador' in t or 'installer' in t or 'instalad' in t for t in said2)
        nothing_fetched = not os.path.isdir(os.path.join(w.RUN + '-a1', 'config', 'update'))
        print('found it: %s, said it cannot do it by itself: %s, downloaded nothing: %s'
              % (found, said_cannot, nothing_fetched))
        ok &= found and said_cannot and nothing_fetched
        print('RESULT', 'PASS' if ok else 'FAIL')
    finally:
        server.shutdown()


if __name__ == '__main__':
    main()
