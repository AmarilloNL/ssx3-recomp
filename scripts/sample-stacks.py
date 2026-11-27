"""Sample a running ssx3.exe from outside: per-thread hot functions and
one stack walk per thread, symbolised from ssx3.pdb next to the exe.
    py scripts/sample-stacks.py [pid] [seconds]
"""
import ctypes as C, ctypes.wintypes as W, sys, time, collections, os

k32 = C.WinDLL('kernel32', use_last_error=True)
dbg = C.WinDLL('dbghelp', use_last_error=True)
k32.OpenProcess.restype = W.HANDLE
k32.OpenThread.restype = W.HANDLE
k32.CreateToolhelp32Snapshot.restype = W.HANDLE
dbg.SymFunctionTableAccess64.restype = C.c_void_p
dbg.SymGetModuleBase64.restype = C.c_uint64

def find_pid():
    snap = k32.CreateToolhelp32Snapshot(2, 0)
    class PE(C.Structure):
        _fields_ = [('dwSize', W.DWORD), ('cntUsage', W.DWORD), ('pid', W.DWORD),
                    ('heap', C.c_size_t), ('mod', W.DWORD), ('threads', W.DWORD),
                    ('ppid', W.DWORD), ('pri', W.LONG), ('flags', W.DWORD),
                    ('exe', C.c_char * 260)]
    pe = PE(); pe.dwSize = C.sizeof(PE)
    ok = k32.Process32First(snap, C.byref(pe))
    while ok:
        if pe.exe.lower() == b'ssx3.exe':
            return pe.pid
        ok = k32.Process32Next(snap, C.byref(pe))
    sys.exit('ssx3.exe not running')

def threads(pid):
    class TE(C.Structure):
        _fields_ = [('dwSize', W.DWORD), ('u', W.DWORD), ('tid', W.DWORD),
                    ('pid', W.DWORD), ('b', W.LONG), ('d', W.LONG), ('f', W.DWORD)]
    snap = k32.CreateToolhelp32Snapshot(4, 0)
    te = TE(); te.dwSize = C.sizeof(TE); out = []
    ok = k32.Thread32First(snap, C.byref(te))
    while ok:
        if te.pid == pid:
            out.append(te.tid)
        ok = k32.Thread32Next(snap, C.byref(te))
    return out

pid = int(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1] != '-' else find_pid()
secs = float(sys.argv[2]) if len(sys.argv) > 2 else 3
hp = k32.OpenProcess(0x0410, False, pid)   # QUERY_INFORMATION | VM_READ
if not hp:
    sys.exit('OpenProcess failed %d' % C.get_last_error())
dbg.SymSetOptions(0x2 | 0x4)               # UNDNAME | DEFERRED_LOADS
buf = C.create_unicode_buffer(1024)
k32.K32GetModuleFileNameExW(hp, None, buf, 1024)
dbg.SymInitializeW(hp, C.c_wchar_p(os.path.dirname(buf.value)), True)

def sym(addr):
    si = C.create_string_buffer(88 + 512)
    C.memmove(si, C.byref(C.c_uint32(88)), 4)
    C.memmove(C.addressof(si) + 80, C.byref(C.c_uint32(500)), 4)
    disp = C.c_uint64()
    if dbg.SymFromAddr(hp, C.c_uint64(addr), C.byref(disp), si):
        return '%s+0x%X' % (C.string_at(C.addressof(si) + 84).decode(), disp.value)
    return '0x%X' % addr

CTX = 1232
def get_ctx(ht):
    raw = C.create_string_buffer(CTX + 16)
    base = (C.addressof(raw) + 15) & ~15
    C.memmove(base + 0x30, C.byref(C.c_uint32(0x10000B)), 4)   # CONTEXT_FULL
    if not k32.GetThreadContext(ht, C.c_void_p(base)):
        return None, None
    return raw, base

def u64(base, off):
    return C.c_uint64.from_address(base + off).value

def walk(ht, base, depth=24):
    sf = C.create_string_buffer(1024)
    a = C.addressof(sf)
    for off, reg in ((0, 0xF8), (32, 0xA0), (48, 0x98)):    # PC, Frame, Stack
        C.c_uint64.from_address(a + off).value = u64(base, reg)
        C.c_uint32.from_address(a + off + 12).value = 3        # AddrModeFlat
    out = []
    fta = C.cast(dbg.SymFunctionTableAccess64, C.c_void_p)
    gmb = C.cast(dbg.SymGetModuleBase64, C.c_void_p)
    for _ in range(depth):
        if not dbg.StackWalk64(0x8664, hp, ht, C.c_void_p(a), C.c_void_p(base),
                               None, fta, gmb, None):
            break
        pc = u64(a, 0)
        if not pc:
            break
        out.append(sym(pc))
    return out

tids = threads(pid)
hts = {t: k32.OpenThread(0x0002 | 0x0008 | 0x0040, False, t) for t in tids}

# Third argument "busy": every thread, and each stretch of 40 ms or more one
# of them spent in guest code (sub_*) without pause, with when it started
# and the frames common to the whole stretch.
if len(sys.argv) > 3 and sys.argv[3] == 'busy':
    IDLE = ('NtWaitFor', 'ZwWaitFor', 'NtDelayExecution', 'NtUserGetMessage',
            'NtRemoveIoCompletion', 'NtUserMsgWaitFor')
    t0 = time.time()
    end = t0 + secs
    cur = {}                                  # tid -> [start, last, common]
    found = []
    while time.time() < end:
        for t, ht in hts.items():
            if not ht or k32.SuspendThread(ht) == 0xFFFFFFFF:
                continue
            _, base = get_ctx(ht)
            leaf = sym(u64(base, 0xF8)) if base else ''
            busy = bool(base) and not leaf.startswith(IDLE)
            st = walk(ht, base, 20) if busy else None
            k32.ResumeThread(ht)
            now = time.time() - t0
            r = cur.get(t)
            if busy and r and now - r[1] < 0.02:
                r[1] = now
                r[2] = [s for s in r[2] if s in st]
                r[3].append(st)
            else:
                if r and r[1] - r[0] >= 0.04:
                    found.append((r[0], t, r[1] - r[0], r[2], r[3]))
                cur[t] = [now, now, st, [st]] if busy else None
        time.sleep(0.002)
    for t, r in cur.items():
        if r and r[1] - r[0] >= 0.04:
            found.append((r[0], t, r[1] - r[0], r[2], r[3]))
    print('pid %d, busy stretches of 40 ms or more over %.0f s' % (pid, secs))
    for start, t, d, common, all_st in sorted(found):
        print('%8.3f s  thread %d  %4.0f ms  %s' % (start, t, d * 1000, ' > '.join(common[:8])))
        # what sits just leaf-side of the common frames, and the leaves
        below = collections.Counter()
        leaves = collections.Counter(st[0] if st else '?' for st in all_st)
        for st in all_st:
            k = st.index(common[0]) if common and common[0] in st else len(st)
            below[' > '.join(st[max(0, k - 3):k])] += 1
        for b, c in below.most_common(6):
            print('            %3d  %s' % (c, b))
        print('            leaves: ' + ', '.join('%s %d' % x for x in leaves.most_common(6)))
    sys.exit(0)

# Third argument: a function name. Follow the one thread whose stack holds
# it, and keep the whole stack of every sample it is not sleeping in, with
# the time: what that thread blocks on, and when.
if len(sys.argv) > 3:
    want = sys.argv[3]
    target = None
    for t, ht in hts.items():
        if ht and k32.SuspendThread(ht) != 0xFFFFFFFF:
            _, base = get_ctx(ht)
            st = walk(ht, base, 40) if base else []
            k32.ResumeThread(ht)
            if any(want in s for s in st):
                target = (t, ht)
                break
    if not target:
        sys.exit('no thread with %s on its stack' % want)
    t, ht = target
    t0 = time.time()
    end = t0 + secs
    stacks = collections.defaultdict(list)
    n = 0
    while time.time() < end:
        if k32.SuspendThread(ht) != 0xFFFFFFFF:
            _, base = get_ctx(ht)
            if base:
                leaf = sym(u64(base, 0xF8))
                if not leaf.startswith('NtDelayExecution'):
                    stacks[tuple(walk(ht, base, 28))].append(time.time() - t0)
            k32.ResumeThread(ht)
        n += 1
        time.sleep(0.002)
    print('pid %d thread %d, %d samples over %.0f s' % (pid, t, n, secs))
    for st, ts in sorted(stacks.items(), key=lambda kv: -len(kv[1])):
        print('\n%d samples at %s' % (len(ts), ' '.join('%.3f' % x for x in ts)))
        for s in st:
            print('      ' + s)
    sys.exit(0)
hits = {t: collections.Counter() for t in tids}
n = 0
end = time.time() + secs
while time.time() < end:
    for t, ht in hts.items():
        if not ht or k32.SuspendThread(ht) == 0xFFFFFFFF:
            continue
        _, base = get_ctx(ht)
        if base:
            hits[t][sym(u64(base, 0xF8))] += 1
        k32.ResumeThread(ht)
    n += 1
    time.sleep(0.01)

print('pid %d, %d samples per thread' % (pid, n))
for t, ht in hts.items():
    if not hits[t]:
        continue
    print('\n=== thread %d ===' % t)
    for s, c in hits[t].most_common(4):
        print('  %5.1f%%  %s' % (100.0 * c / n, s))
    if k32.SuspendThread(ht) != 0xFFFFFFFF:
        raw, base = get_ctx(ht)
        if base:
            for s in walk(ht, base):
                print('      ' + s)
        k32.ResumeThread(ht)
