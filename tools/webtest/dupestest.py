"""The duplicate files of the shared folders: the list, the marks and the deletion.

usage: python -I dupestest.py

Three shared folders of the test profile hold copies of the same contents under
different names. Checked: that each group of equal contents comes out with one copy
offered and the rest as copies, that a file with contents of its own is left out, that
"mark the surplus copies" leaves the offered one alone, that a group with everything
marked is refused, that the deletion takes the marked ones off the disc and leaves the
copy which was not marked, and that the file left over goes on being shared.

Nothing is asked on the Internet, nothing of the real profile is touched, and the files
are deleted outright (RemoveFilesToBin=0) so that the recycle bin stays clean.
"""
import ctypes
import os
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import webtest as w  # noqa: E402
import uitest as u  # noqa: E402
import ratetest as r  # noqa: E402
import btuitest  # noqa: E402
import apitest  # noqa: E402

MP_PEGASO_DUPES = 11003
IDC_DU_HINT, IDC_DU_LIST, IDC_DU_INFO = 5213, 5214, 5215
IDC_DU_MARK, IDC_DU_DELETE, IDC_DU_RESCAN = 5216, 5217, 5218
WM_GETTEXT = 0x000D
LVM_GETITEMSTATE = 0x102C
LVIS_STATEIMAGEMASK = 0xF000
IDOK, IDCANCEL, IDYES, IDNO = 1, 2, 6, 7
TITLE = 'Archivos duplicados'


def text_of(hwnd):
    buf = ctypes.create_unicode_buffer(4096)
    u.user32.SendMessageW(hwnd, WM_GETTEXT, 4096, ctypes.addressof(buf))
    return buf.value


def dialog(pid, hwnd):
    for h, t in u.top_windows(pid):
        if h != hwnd and t == TITLE:
            return h
    return None


def message_box(pid, known):
    """The box which ::MessageBox puts up, with everything its children say."""
    for h, t in u.top_windows(pid):
        if h not in known and t == 'Pegaso':
            said = []

            def cb(child, _):
                said.append(text_of(child))
                return True

            u.user32.EnumChildWindows(h, u.EnumProc(cb), 0)
            return h, ' | '.join(s for s in said if s)
    return None, ''


def wait_box(pid, known, seconds=20):
    t0 = time.time()
    while time.time() - t0 < seconds:
        h, said = message_box(pid, known)
        if h:
            time.sleep(1)                       # let it finish putting up its buttons
            return h, message_box(pid, known)[1] or said
        time.sleep(0.5)
    return None, ''


def class_of(hwnd):
    buf = ctypes.create_unicode_buffer(128)
    u.user32.GetClassNameW(hwnd, buf, 128)
    return buf.value


def buttons(box):
    """The identifiers of the buttons of the box: one box of "accept" alone answers to 2."""
    found = []

    def cb(child, _):
        if class_of(child) == 'Button':
            found.append(u.user32.GetDlgCtrlID(child))
        return True

    u.user32.EnumChildWindows(box, u.EnumProc(cb), 0)
    return found


def answer(box, *wanted):
    """Presses the first of the buttons asked for which the box has, and waits for it to go."""
    ids = buttons(box)
    which = next((i for i in wanted if i in ids), ids[0] if len(ids) == 1 else None)
    if which is None:
        print('    the box has buttons %s, none of %s' % (ids, list(wanted)))
        return False
    for _ in range(20):
        u.user32.PostMessageW(box, u.WM_COMMAND, which, 0)
        time.sleep(0.5)
        if not u.user32.IsWindow(box):
            return True
    return False


def rows(lv, mem):
    """Every column, empty cells included: this list keeps its text in the control."""
    n = u.user32.SendMessageW(lv, u.LVM_GETITEMCOUNT, 0, 0)
    return [u.row_text(lv, mem, i) for i in range(n)]


def checks(lv):
    n = u.user32.SendMessageW(lv, u.LVM_GETITEMCOUNT, 0, 0)
    return [bool((u.user32.SendMessageW(lv, LVM_GETITEMSTATE, i, LVIS_STATEIMAGEMASK) >> 12) == 2) for i in range(n)]


def set_check(lv, mem, index, on):
    item = u.LVITEM(stateMask=LVIS_STATEIMAGEMASK, state=(2 if on else 1) << 12)
    mem.write(item)
    u.user32.SendMessageW(lv, u.LVM_SETITEMSTATE, index, mem.addr)


def shared():
    status, listed = apitest.call('GET', '/api/v1/shared')
    return {f['name']: f for f in listed['files']} if status == 200 else {}


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    ok = True

    def check(what, cond, detail=''):
        nonlocal ok
        print('  %-70s %s %s' % (what, 'ok' if cond else 'FAIL', '' if cond else detail))
        ok &= bool(cond)

    btuitest.deploy()
    dir_a = os.path.join(w.RUN, 'Compartido A')
    dir_b = os.path.join(w.RUN, 'Compartido B')
    for folder in (dir_a, dir_b):
        shutil.rmtree(folder, ignore_errors=True)
    r.make_instance(w.RUN, 4700, 'ApiEnabled=1\nApiPort=%d\nApiToken=%s\nRemoveFilesToBin=0\n'
                    % (apitest.PORT, apitest.TOKEN))
    incoming = os.path.join(w.RUN, 'Incoming')
    for folder in (dir_a, dir_b, incoming):
        os.makedirs(folder, exist_ok=True)
    # the two shared folders besides the download folder, which is always shared
    open(os.path.join(w.RUN, 'config', 'shareddir.dat'), 'w', encoding='ascii', newline='\r\n').write(
        '%s\\\n%s\\\n' % (dir_a, dir_b))

    # group of three copies under three names, group of two, and one file of its own
    one = os.urandom(300000)
    two = os.urandom(410000)
    alone = os.urandom(120000)
    copies_one = [os.path.join(dir_a, 'Video.prueba.mkv'), os.path.join(dir_b, 'Video.prueba.mkv'),
                  os.path.join(incoming, 'Video.prueba (copia).mkv')]
    copies_two = [os.path.join(dir_a, 'Curso.avi'), os.path.join(dir_b, 'Curso de prueba.avi')]
    only = os.path.join(dir_a, 'Manual.pdf')
    for path in copies_one:
        open(path, 'wb').write(one)
    for path in copies_two:
        open(path, 'wb').write(two)
    open(only, 'wb').write(alone)

    p = r.start(w.RUN)
    mem = None
    try:
        hwnd = u.main_window(p.pid)
        mem = u.Remote(p.pid)
        t0 = time.time()
        while time.time() - t0 < 120 and len(shared()) < 3:
            time.sleep(2)
        print('    shared on eD2K after %.0f s: %s' % (time.time() - t0, sorted(shared())))
        check('one copy of each contents is shared, the file of its own too', len(shared()) == 3
              and 'Manual.pdf' in shared(), sorted(shared()))

        u.user32.PostMessageW(hwnd, u.WM_COMMAND, MP_PEGASO_DUPES, 0)
        time.sleep(3)
        dlg = dialog(p.pid, hwnd)
        check('the window opens', dlg is not None, u.top_windows(p.pid))
        if dlg is None:
            print('RESULT FAIL')
            return
        known = (hwnd, dlg)
        lv = u.find_child(dlg, IDC_DU_LIST)
        listed = rows(lv, mem)
        for row in listed:
            print('    ', row)
        print('    summary:', text_of(u.find_child(dlg, IDC_DU_INFO)))
        print('    screenshot:', u.screenshot(dlg, 'shot_dupes.png'))

        groups = {}
        for row in listed:
            groups.setdefault(row[0], []).append(row)
        check('the copies of the same contents come out as one group, whatever they are called',
              len(listed) == 5 and len(groups) == 2 and sorted(len(g) for g in groups.values()) == [2, 3], listed)
        check('each group offers one copy and holds the rest back',
              bool(groups) and all(len([x for x in g if x[4] == 'se ofrece']) == 1
                                   and len([x for x in g if x[4] == 'copia']) == len(g) - 1
                                   for g in groups.values()), [[x[4] for x in g] for g in groups.values()])
        paths = {os.path.join(row[2], row[1]) for row in listed}
        check('the files of the list are the copies which are on the disc',
              paths == set(copies_one) | set(copies_two), sorted(paths))
        check('a file with contents of its own is left out', only not in paths)
        info = text_of(u.find_child(dlg, IDC_DU_INFO))
        check('the summary counts the groups, the surplus copies and the space',
              '2 grupos' in info and '3 copias sobrantes' in info, info)
        check('the window says what it does', 'marca las copias' in text_of(u.find_child(dlg, IDC_DU_HINT)),
              text_of(u.find_child(dlg, IDC_DU_HINT)))
        # the window is modal on purpose: the shared files cannot change under the list
        check('while the window is open the rest of Pegaso waits', not u.user32.IsWindowEnabled(hwnd))

        # ---- nothing marked: the button says so and deletes nothing
        u.user32.PostMessageW(dlg, u.WM_COMMAND, IDC_DU_DELETE, 0)
        box, said = wait_box(p.pid, known)
        check('with nothing marked nothing is deleted', 'No hay nada marcado' in said, said)
        check('... and the box closes', bool(box) and answer(box, IDOK, IDCANCEL))

        # ---- a group with every copy marked is refused
        for i, row in enumerate(listed):
            set_check(lv, mem, i, row[0] == '1')
        u.user32.PostMessageW(dlg, u.WM_COMMAND, IDC_DU_DELETE, 0)
        box, said = wait_box(p.pid, known)
        check('a group with all its copies marked is refused, and names itself',
              'Cada grupo conserva' in said and 'grupo 1' in said, said)
        check('... and the box closes', bool(box) and answer(box, IDOK, IDCANCEL))
        check('... and the files are all still there', all(os.path.isfile(x) for x in copies_one + copies_two))

        # ---- mark the surplus copies
        u.user32.PostMessageW(dlg, u.WM_COMMAND, IDC_DU_MARK, 0)
        time.sleep(1)
        marked = checks(lv)
        print('    marked:', list(zip([row[4] for row in listed], marked)))
        check('"mark the surplus copies" marks the copies and leaves the one offered alone',
              len(marked) == len(listed) and all(m == (row[4] == 'copia') for row, m in zip(listed, marked)), marked)

        # ---- delete
        u.user32.PostMessageW(dlg, u.WM_COMMAND, IDC_DU_DELETE, 0)
        box, said = wait_box(p.pid, known)
        check('it asks before deleting, saying how many and how much', '3 archivos' in said and 'liberar' in said, said)
        check('... and the box closes', bool(box) and answer(box, IDNO))
        check('answering no deletes nothing', all(os.path.isfile(x) for x in copies_one + copies_two))

        u.user32.PostMessageW(dlg, u.WM_COMMAND, IDC_DU_DELETE, 0)
        box, said = wait_box(p.pid, known)
        check('it asks again', bool(box) and answer(box, IDYES), said)
        box, said = wait_box(p.pid, known, 60)
        check('it says what it deleted', '3 archivos borrados' in said, said)
        check('... and the box closes', bool(box) and answer(box, IDOK, IDCANCEL))
        left_one = [x for x in copies_one if os.path.isfile(x)]
        left_two = [x for x in copies_two if os.path.isfile(x)]
        print('    left on the disc:', left_one + left_two)
        check('each group keeps exactly the copy which was not marked',
              len(left_one) == 1 and len(left_two) == 1, left_one + left_two)
        check('the file of its own is untouched', os.path.isfile(only))
        check('the list empties and says that there is nothing left',
              rows(lv, mem) == [] and 'No se han encontrado' in text_of(u.find_child(dlg, IDC_DU_INFO)),
              text_of(u.find_child(dlg, IDC_DU_INFO)))

        # ---- search again: the folders are read once more and still hold no duplicate
        u.user32.PostMessageW(dlg, u.WM_COMMAND, IDC_DU_RESCAN, 0)
        box, said = wait_box(p.pid, known)
        check('searching again asks first', 'Seguir' in said, said)
        check('... and the box closes', bool(box) and answer(box, IDYES))
        t0 = time.time()
        while time.time() - t0 < 60 and len(shared()) < 3:
            time.sleep(2)
        check('after reading the folders again there is no duplicate', rows(lv, mem) == [], rows(lv, mem))
        again = shared()
        print('    shared after the rescan:', sorted(again))
        check('the copy left over goes on being shared, the one deleted does not',
              len(again) == 3 and all(os.path.basename(x) in again for x in left_one + left_two + [only]), sorted(again))

        u.user32.PostMessageW(dlg, u.WM_COMMAND, 2, 0)
        time.sleep(2)
        check('still running', p.poll() is None)
    finally:
        if mem:
            mem.close()
        if not w.close_gracefully(p, 60):
            p.kill()

    print('RESULT', 'PASS' if ok else 'FAIL')


if __name__ == '__main__':
    main()
