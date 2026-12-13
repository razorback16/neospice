# gdb probe: d_source's TIME == 0 read of all_timepoints[*row_index]
# (d_source/cfunc.mod:1087, line 1089 of the generated cfunc.c of the
# reference build).  Prints the source line it stopped on, depth, row_index,
# the size requested for all_timepoints (calloc(depth, sizeof(double)),
# cfunc.mod:1007) and the value read.
import gdb

LOCATION = 'digital/d_source/cfunc.c:1089'


class TableRead(gdb.Breakpoint):
    def stop(self):
        frame = gdb.newest_frame()
        sal = frame.find_sal()
        with open(sal.symtab.fullname()) as fh:
            text = fh.read().splitlines()[sal.line - 1].strip()
        loc = gdb.parse_and_eval('loc')
        row = int(gdb.parse_and_eval('*row_index'))
        requested = int(loc['depth']) * gdb.lookup_type('double').sizeof
        value = float(loc['all_timepoints'][row])
        print('GDB| %s:%d: %s' % (sal.symtab.filename, sal.line, text))
        print('GDB| depth=%d row_index=%d all_timepoints requested bytes=%d value read=%r'
              % (int(loc['depth']), row, requested, value))
        return False


gdb.execute('set breakpoint pending on')
TableRead(LOCATION, internal=True)
gdb.execute('run')
