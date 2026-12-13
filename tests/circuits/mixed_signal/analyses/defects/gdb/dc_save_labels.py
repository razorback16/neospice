# gdb probe: every EVTop_save call (op flag, step label) with the value of the
# first .dc sweep element: VSRCdcValue for a voltage source, RESresist of the
# instance and REStempCoeffe of its model for a resistor.
import gdb


class OpSave(gdb.Breakpoint):
    def stop(self):
        frame = gdb.newest_frame()
        line = 'GDB| EVTop_save from %s: op=%d step=%r' % (
            frame.older().name(), int(gdb.parse_and_eval('op')),
            float(gdb.parse_and_eval('step')))
        job = gdb.parse_and_eval('ckt')['CKTcurJob']
        if frame.older().name() == 'DCtrCurv':
            elt = job.cast(gdb.lookup_type('TRCV').pointer())['TRCVvElt'][0]
            mod_type = int(elt['GENmodPtr']['GENmodType'])
            device = gdb.parse_and_eval('DEVices')[mod_type]['DEVpublic']['name'].string()
            if device == 'Resistor':
                inst = elt.cast(gdb.lookup_type('RESinstance').pointer())
                model = elt['GENmodPtr'].cast(gdb.lookup_type('RESmodel').pointer())
                line += ' RESresist=%r model REStempCoeffe=%r' % (
                    float(inst['RESresist']), float(model['REStempCoeffe']))
            else:
                inst = elt.cast(gdb.lookup_type('VSRCinstance').pointer())
                line += ' VSRCdcValue=%r' % float(inst['VSRCdcValue'])
        print(line)
        return False


OpSave('EVTop_save', internal=True)
gdb.execute('run')
