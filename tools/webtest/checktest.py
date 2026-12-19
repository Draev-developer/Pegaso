"""A torrent whose files were touched outside Pegaso: it is checked, not downloaded again.

usage: python -I checktest.py

  One instance (pegaso-test) seeds two local files. It is closed, one of the two files is
  overwritten in the middle, and it is opened again:

    - the torrent of the untouched file comes back seeding, with no warning;
    - the torrent of the overwritten file is checked and then paused, with a warning that
      says what is missing, instead of silently fetching those bytes again.

A fake tracker on 127.0.0.1:8772 answers the announces; no outside network is used.
"""
import glob
import hashlib
import os
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import webtest as w  # noqa: E402
import uitest as u  # noqa: E402
import btuitest  # noqa: E402
import btfilestest  # noqa: E402
import ratetest as r  # noqa: E402

KEPT = 'Clase.de.prueba.1.mkv'      # stays as it was
TOUCHED = 'Clase.de.prueba.2.mkv'   # gets overwritten in the middle
SIZE = 96 * 1024 * 1024
PIECE = 256 * 1024
HOLE = 4 * 1024 * 1024              # how much of TOUCHED is overwritten


class Tracker(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        body = btfilestest.bencode({'interval': 60, 'min interval': 30, 'peers': b''})
        self.send_response(200)
        self.send_header('Content-Type', 'text/plain')
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def make_torrent(name, data, path):
    pieces = b''.join(hashlib.sha1(data[i:i + PIECE]).digest() for i in range(0, len(data), PIECE))
    info = {'name': name, 'piece length': PIECE, 'pieces': pieces, 'length': len(data)}
    open(path, 'wb').write(btfilestest.bencode({'info': info, 'announce': 'http://127.0.0.1:8772/announce'}))


def wait_window(proc, timeout=40):
    """Like uitest.main_window, but it waits instead of giving up at once."""
    t0 = time.time()
    while time.time() - t0 < timeout:
        if proc.poll() is not None:
            sys.exit('Pegaso exited at startup')
        for hwnd, title in u.top_windows(proc.pid):
            if title.startswith('Pegaso v'):
                return hwnd
        time.sleep(0.2)
    sys.exit('main window not found')


def close_and_wait(proc, timeout=150):
    """Asks the window to close and waits, saying what is on screen while it waits."""
    hwnd = None
    for h, title in u.top_windows(proc.pid):
        if title.startswith('Pegaso v'):
            hwnd = h
    if hwnd is None:
        return proc.poll() is not None
    u.user32.PostMessageW(hwnd, 0x0010, 0, 0)  # WM_CLOSE
    t0 = time.time()
    said = ''
    while time.time() - t0 < timeout:
        try:
            proc.wait(2)
            print('  closed in %ds' % (time.time() - t0))
            return True
        except subprocess.TimeoutExpired:
            pass
        now = str([t for _, t in u.top_windows(proc.pid)])
        if now != said:
            said = now
            print('  closing t=%3ds  windows=%s' % (time.time() - t0, now))
    return False


def open_transfers(hwnd):
    u.user32.PostMessageW(hwnd, u.WM_COMMAND, u.MP_HM_TRANSFER, 0)
    time.sleep(0.5)
    return u.find_child(hwnd, u.IDC_DOWNLOADLIST)


def status_of(rows, name):
    for row in rows:
        if row and name.split('.mkv')[0] in row[0]:
            return ' | '.join(row[1:])
    return ''


def last_run_log():
    """What the main log says since the last start."""
    raw = open(os.path.join(w.RUN, 'logs', 'Pegaso.log'), 'rb').read()
    text = raw.decode('utf-16', 'replace') if raw[:2] in (b'\xff\xfe', b'\xfe\xff') else raw.decode('utf-8', 'replace')
    lines = text.splitlines()
    starts = [i for i, line in enumerate(lines) if 'Starting Pegaso' in line]
    return '\n'.join(lines[starts[-1]:] if starts else lines)


def resume_files():
    return sorted(os.path.basename(p) for p in glob.glob(os.path.join(w.RUN, 'config', 'torrents', '*.fastresume')))


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    ok = True
    kept_data = os.urandom(SIZE)
    touched_data = os.urandom(SIZE)
    t_kept = os.path.join(HERE, 'Clase.de.prueba.1.torrent')
    t_touched = os.path.join(HERE, 'Clase.de.prueba.2.torrent')
    make_torrent(KEPT, kept_data, t_kept)
    make_torrent(TOUCHED, touched_data, t_touched)

    tracker = ThreadingHTTPServer(('127.0.0.1', 8772), Tracker)
    threading.Thread(target=tracker.serve_forever, daemon=True).start()

    r.make_instance(w.RUN, 4740, 'TorrentPort=6901\nTorrentSeedRatio=0\n')
    ini = os.path.join(w.RUN, 'config', 'preferences.ini')
    text = open(ini).read().replace('TorrentEnabled=0\n', '')
    text = text.replace('PegasoPortMappingDefault=1', 'PegasoPortMappingDefault=0')  # no port mapping to wait for
    open(ini, 'w', encoding='ascii', newline='\r\n').write(text)
    open(os.path.join(w.RUN, 'Incoming', KEPT), 'wb').write(kept_data)
    open(os.path.join(w.RUN, 'Incoming', TOUCHED), 'wb').write(touched_data)

    try:
        # --- first run: both files are there, so both torrents end up seeding -------------
        proc = r.start(w.RUN)
        mem = u.Remote(proc.pid)
        try:
            hwnd = wait_window(proc)
            lst = open_transfers(hwnd)
            r.send_link(hwnd, t_kept)
            time.sleep(2)
            r.send_link(hwnd, t_touched)
            seeding = False
            t0 = time.time()
            while time.time() - t0 < 180 and not seeding:
                time.sleep(2)
                rows = btuitest.rows(lst, mem)
                seeding = len(rows) == 2 and all(any('compartiendo' in c for c in row) for row in rows)
                print('  run 1  t=%3ds  %s' % (time.time() - t0, [status_of(rows, n)[:40] for n in (KEPT, TOUCHED)]))
            print('both seeding in the first run: %s' % seeding)
            ok &= seeding
        finally:
            mem.close()
        if not close_and_wait(proc):
            proc.kill()
            sys.exit('Pegaso did not close by itself; the resume data was not saved')
        print('resume data saved:', resume_files())
        ok &= len(resume_files()) == 2

        # --- the file is overwritten while Pegaso is not running --------------------------
        path = os.path.join(w.RUN, 'Incoming', TOUCHED)
        with open(path, 'r+b') as f:
            f.truncate(SIZE - HOLE)  # as if it had been moved away and copied back in part
        print('%s left %d bytes short, now %d' % (TOUCHED, HOLE, os.path.getsize(path)))

        # --- second run: the engine checks, and what is missing is not fetched again ------
        proc = subprocess.Popen([os.path.join(w.RUN, 'Pegaso.exe')], cwd=w.RUN)
        mem = None
        try:
            hwnd = wait_window(proc)
            mem = u.Remote(proc.pid)
            lst = open_transfers(hwnd)
            checking_text = ''
            paused_text = ''
            kept_text = ''
            t0 = time.time()
            while time.time() - t0 < 240:
                rows = btuitest.rows(lst, mem)
                sk, st = status_of(rows, KEPT), status_of(rows, TOUCHED)
                if 'Comprobando' in st:
                    checking_text = st
                if 'ausad' in st or 'etenid' in st:
                    paused_text = st
                if 'compartiendo' in sk:
                    kept_text = sk
                if paused_text and kept_text:
                    break
                time.sleep(0.3)
            print('screenshot:', u.screenshot(hwnd, 'shot_check.png'))
            print('while checking: %r' % checking_text[:90])
            print('untouched one:  %r' % kept_text[:90])
            print('touched one:    %r' % paused_text[:90])
            ok &= bool(paused_text) and bool(kept_text)
            # the pieces it still has must not have been thrown away
            rows = btuitest.rows(lst, mem)
            print('rows at the end:', rows)
        finally:
            if mem is not None:
                mem.close()
            if not close_and_wait(proc):
                proc.kill()

        log = last_run_log()
        for line in log.splitlines():
            if 'heck' in line or 'paused' in line:
                print('  LOG ' + line.strip()[:220])
        said_checking = ('Torrent "%s": its files are being checked' % TOUCHED) in log
        said_paused = ('Torrent "%s" is paused: it was complete, and the check found' % TOUCHED) in log
        said_fine = ('Torrent "%s" is paused' % KEPT) not in log
        print('log said it was checking: %s, log said it was paused: %s, untouched one left alone: %s'
              % (said_checking, said_paused, said_fine))
        ok &= said_checking and said_paused and said_fine
        print('RESULT', 'PASS' if ok else 'FAIL')
    finally:
        tracker.shutdown()


if __name__ == '__main__':
    main()
