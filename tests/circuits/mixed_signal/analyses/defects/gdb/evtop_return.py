# gdb probe: the caller and the return value of every EVTop call
# (E_ITERLIM = E_PRIVATE + 3 = 103, sperror.h:18, iferrmsg.h:41).
import gdb


class EvtopReturn(gdb.FinishBreakpoint):
    def __init__(self, frame, caller):
        super().__init__(frame, internal=True)
        self.caller = caller

    def stop(self):
        print('GDB| EVTop from %s returned %d' % (self.caller, int(self.return_value)))
        return False


class EvtopEntry(gdb.Breakpoint):
    def stop(self):
        frame = gdb.newest_frame()
        EvtopReturn(frame, frame.older().name())
        return False


EvtopEntry('EVTop', internal=True)
gdb.execute('run')
