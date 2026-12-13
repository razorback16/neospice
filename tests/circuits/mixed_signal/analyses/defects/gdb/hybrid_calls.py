# gdb probe: every EVTcall_hybrids entry (caller, CKTtime,
# g_mif_info.breakpoint.current, number of hybrids) and every hybrid that the
# loop of evtcall_hybrids.c:78-85 calls.  Calls made while
# g_mif_info.circuit.anal_type is MIF_TRAN (the time steps of a transient) are
# not printed, so that a warm run shows only its operating points and the
# analyses after the transient.
import gdb


def in_transient():
    return int(gdb.parse_and_eval('g_mif_info.circuit.anal_type == MIF_TRAN')) != 0


class CallHybrids(gdb.Breakpoint):
    def stop(self):
        if in_transient():
            return False
        frame = gdb.newest_frame()
        ckt = gdb.parse_and_eval('ckt')
        print('GDB| EVTcall_hybrids from %s: CKTtime=%r breakpoint.current=%r num_hybrids=%d'
              % (frame.older().name(), float(ckt['CKTtime']),
                 float(gdb.parse_and_eval('g_mif_info.breakpoint.current')),
                 int(ckt['evt']['counts']['num_hybrids'])))
        return False


class HybridLoad(gdb.Breakpoint):
    def stop(self):
        frame = gdb.newest_frame()
        if frame.older().name() == 'EVTcall_hybrids' and not in_transient():
            name = gdb.parse_and_eval('inst')['gen']['GENname'].string()
            print('GDB|   hybrid called: %s' % name)
        return False


CallHybrids('EVTcall_hybrids', internal=True)
HybridLoad('EVTload_with_event', internal=True)
gdb.execute('run')
