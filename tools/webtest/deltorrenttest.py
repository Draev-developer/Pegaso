"""The .torrent file is taken away once its download is in the list.

usage: python -I deltorrenttest.py

  Two runs of one instance (pegaso-test), each one handed a .torrent which sits in a folder
  of its own:

    - as Pegaso comes, the download appears in the list and the .torrent is gone from the
      folder the user took it from, with a line in the log saying so;
    - with TorrentDeleteAdded=0 in preferences.ini the download appears just the same and
      the .torrent is left where it was.

  Only a .torrent of the user's own is taken away. A torrent which Pegaso itself made is
  seeded without passing through here (AddSeed, see PegasoTorrentCreate.cpp), the copies
  Pegaso writes in config\torrents are its own, and the watched folder moves what it took
  to "added" by itself: createtest.py and autotest.py look at those.

  No outside network is used: the torrent names a tracker on 127.0.0.1:9, which answers
  nothing, and the only peer would be the instance itself.
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import webtest as w  # noqa: E402
import uitest as u  # noqa: E402
import btuitest  # noqa: E402
import ratetest as r  # noqa: E402
from renametest import make_torrent  # noqa: E402

FOLDER = 'Mis torrents'     # where the .torrent waits, as if the user had just saved it
NAME = 'Curso.de.prueba.mkv'


def one_run(delete):
    """Hands over one .torrent and says (is the download listed, is the .torrent still there)."""
    r.make_instance(w.RUN, 4700)
    # Of two lines with the same name Windows reads the first, so the lines which are already
    # in the preferences of the bench are replaced instead of others being added below them.
    ini = os.path.join(w.RUN, 'config', 'preferences.ini')
    text = (open(ini, encoding='latin-1').read()
            .replace('TorrentEnabled=0', 'TorrentEnabled=1\nTorrentPort=4720')
            .replace('TorrentDeleteAdded=0', 'TorrentDeleteAdded=%d' % delete))
    with open(ini, 'w', encoding='ascii', newline='\r\n') as f:
        f.write(text)
    source = os.path.join(w.RUN, 'Incoming', NAME)
    with open(source, 'wb') as f:
        f.write(os.urandom(400000))
    folder = os.path.join(w.RUN, FOLDER)
    os.makedirs(folder, exist_ok=True)
    torrent = os.path.join(folder, 'curso.torrent')
    make_torrent(source, torrent)
    os.remove(source)           # the download starts from nothing, as any other would

    listed, mem = [], None
    proc = r.start(w.RUN)
    try:
        hwnd = u.main_window(proc.pid)
        u.user32.PostMessageW(hwnd, u.WM_COMMAND, u.MP_HM_TRANSFER, 0)
        time.sleep(1)
        lv = u.find_child(hwnd, u.IDC_DOWNLOADLIST)
        mem = u.Remote(proc.pid)
        subprocess.run([os.path.join(w.RUN, 'Pegaso.exe'), torrent], timeout=60)
        for _ in range(20):     # reading the file and starting the download takes a moment
            time.sleep(1)
            listed = [row[0] for row in btuitest.rows(lv, mem)]
            if listed and not (os.path.isfile(torrent) and delete):
                break
    finally:
        if mem:
            mem.close()
        if not w.close_gracefully(proc, 60):
            proc.kill()
    said = []
    log = os.path.join(w.RUN, 'logs', 'Pegaso.log')
    if os.path.isfile(log):
        text = open(log, 'rb').read().decode('utf-16-le', 'replace')
        said = [line.strip()[20:] for line in text.splitlines() if 'torrent file' in line]
    return listed, os.path.isfile(torrent), said


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    ok = True

    def check(what, cond, detail=''):
        nonlocal ok
        print('  %-70s %s %s' % (what, 'ok' if cond else 'FAIL', '' if cond else detail))
        ok &= bool(cond)

    btuitest.deploy()

    print('as Pegaso comes:')
    # TorrentDeleteAdded=0 is in the preferences every test starts from, so that the .torrent
    # files of the bench are not taken away: here it goes back to what a user would have.
    listed, there, said = one_run(True)
    print('    downloads: %s' % listed)
    print('    log: %s' % (said[-1] if said else 'nothing'))
    check('the .torrent handed over becomes a download', listed == [NAME], listed)
    check('... and it is no longer in the folder it came from', not there)
    check('... and the log says it has been removed',
          bool(said) and 'has been removed' in said[-1], said)

    print('with TorrentDeleteAdded=0:')
    listed, there, said = one_run(False)
    print('    downloads: %s' % listed)
    check('the .torrent handed over becomes a download', listed == [NAME], listed)
    check('... and it is left where it was', there)
    check('... and nothing is said about removing it', not said, said)

    print('RESULT', 'PASS' if ok else 'FAIL')


if __name__ == '__main__':
    main()
