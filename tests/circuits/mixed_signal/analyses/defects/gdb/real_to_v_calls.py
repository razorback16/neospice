# gdb probe: every call of the real_to_v instances a3 (gain 2) and a6 (gain 0)
# of rtv_gain_const with 0 < TIME <= 2 ns: the call type, TIME, the input,
# the caller chain (MIFload for ANALOG calls, EVTcall_hybrids for the EVENT
# call after an accepted step), and the TS/VS event blocks
# (t[0], t[1], v[0], v[1]; real_to_v/cfunc.mod:18-31) before the call and,
# with the output, after it.
import gdb

INSTANCES = ('a3', 'a6')
LAST_TIME = 2e-9


def state():
    t = gdb.parse_and_eval('(double *) cm_event_get_ptr(0, 0)')
    v = gdb.parse_and_eval('(double *) cm_event_get_ptr(1, 0)')
    return 't=[%r, %r] v=[%r, %r]' % (float(t[0]), float(t[1]), float(v[0]), float(v[1]))


class Done(gdb.FinishBreakpoint):
    def __init__(self, frame, out):
        super().__init__(frame, internal=True)
        self.out = out

    def stop(self):
        print('GDB|   after:  %s out=%r'
              % (state(), float(gdb.parse_and_eval('*(double *) %d' % self.out))))
        return False


class Entry(gdb.Breakpoint):
    def stop(self):
        mp = gdb.parse_and_eval('mif_private')
        name = gdb.parse_and_eval('g_mif_info.instance')['gen']['GENname'].string()
        time = float(mp['circuit']['time'])
        if name not in INSTANCES or not 0.0 < time <= LAST_TIME:
            return False
        frame = gdb.newest_frame()
        callers, f = [], frame.older()
        while f is not None and len(callers) < 3:
            callers.append(f.name())
            f = f.older()
        dptr = gdb.lookup_type('double').pointer()
        print('GDB| %s call_type=%s time=%r in=%r gain=%r transition_time=%r via %s' % (
            name, str(mp['circuit']['call_type']), time,
            float(mp['conn'][0]['port'][0]['input']['pvalue'].cast(dptr).dereference()),
            float(mp['param'][0]['element'][0]['rvalue']),
            float(mp['param'][1]['element'][0]['rvalue']), ' <- '.join(callers)))
        print('GDB|   before: %s' % state())
        out = int(gdb.parse_and_eval('(long) &mif_private->conn[1]->port[0]->output.rvalue'))
        Done(frame, out)
        return False


gdb.execute('set breakpoint pending on')
Entry('ucm_real_to_v', internal=True)
gdb.execute('run')
