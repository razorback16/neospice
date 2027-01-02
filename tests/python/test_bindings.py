import os

import numpy as np
import pytest

import neospice

CIRCUITS_DIR = os.path.join(os.path.dirname(__file__), "..", "circuits")


class TestEnums:
    def test_ac_mode_values(self):
        assert hasattr(neospice, "ACMode")
        assert neospice.ACMode.DEC is not None
        assert neospice.ACMode.OCT is not None
        assert neospice.ACMode.LIN is not None

    def test_integration_method_values(self):
        assert hasattr(neospice, "IntegrationMethod")
        assert neospice.IntegrationMethod.TRAPEZOIDAL is not None
        assert neospice.IntegrationMethod.GEAR2 is not None


class TestSimulatorOptions:
    def test_defaults(self):
        opts = neospice.SimulatorOptions()
        assert opts.reltol == 1e-3
        assert opts.abstol == 1e-12
        assert opts.vntol == 1e-6
        assert opts.trtol == 7.0
        assert opts.gmin == 1e-12
        assert opts.max_iter == 100
        assert opts.itl4 == 50
        assert opts.method == "trap"

    def test_custom_values(self):
        opts = neospice.SimulatorOptions()
        opts.reltol = 1e-4
        assert opts.reltol == 1e-4

    def test_circuit_options_accessible(self):
        sim = neospice.Simulator()
        ckt = sim.parse("Test\nV1 a 0 DC 1\nR1 a 0 1k\n.op\n.end\n")
        assert ckt.options.reltol == 1e-3
        ckt.options.reltol = 1e-4
        assert ckt.options.reltol == 1e-4


class TestSourceSpecs:
    def test_source_spec_defaults(self):
        spec = neospice.SourceSpec()
        assert spec.dc == 0.0
        assert spec.ac_mag == 0.0
        assert spec.ac_phase == 0.0

    def test_pulse_spec_defaults(self):
        spec = neospice.PulseSpec()
        assert spec.v1 == 0.0
        assert spec.v2 == 0.0

    def test_sin_spec_defaults(self):
        spec = neospice.SinSpec()
        assert spec.vo == 0.0
        assert spec.va == 0.0


class TestDCSweepParam:
    def test_fields(self):
        p = neospice.DCSweepParam()
        p.source_name = "V1"
        p.start = 0.0
        p.stop = 5.0
        p.step = 0.1
        assert p.source_name == "V1"
        assert p.stop == 5.0


class TestSimulatorLoadParse:
    def test_load_file(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        assert isinstance(ckt, neospice.Circuit)
        assert ckt.title == "resistor divider"

    def test_parse_string(self):
        sim = neospice.Simulator()
        ckt = sim.parse("Test\nV1 a 0 DC 1\nR1 a 0 1k\n.op\n.end\n")
        assert isinstance(ckt, neospice.Circuit)
        assert "a" in ckt.node_names()

    def test_circuit_introspection(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        nodes = ckt.node_names()
        assert "in" in nodes
        assert "mid" in nodes
        devs = ckt.device_names()
        assert len(devs) == 3  # V1, R1, R2


class TestParseCircuit:
    def test_parse_and_inspect(self):
        sim = neospice.Simulator()
        ckt = sim.parse("""Divider
V1 in 0 DC 0
R1 in out 1k
R2 out 0 1k
.op
.end
""")
        assert isinstance(ckt, neospice.Circuit)
        assert ckt.title == "divider"


class TestDCResult:
    def test_voltage_divider(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        result = sim.run_dc(ckt)
        assert isinstance(result, neospice.DCResult)
        assert abs(result.voltage("mid") - 5.0) < 0.01
        assert result.status.converged

    def test_signal_names(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        result = sim.run_dc(ckt)
        names = result.signal_names()
        assert isinstance(names, list)
        assert len(names) > 0

    def test_diff(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        result = sim.run_dc(ckt)
        diff = result.diff("in", "mid")
        assert abs(diff - 5.0) < 0.01

    def test_missing_node_raises_key_error(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        result = sim.run_dc(ckt)
        try:
            result.voltage("nonexistent")
            assert False, "Should have raised"
        except KeyError:
            pass

    def test_current(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        result = sim.run_dc(ckt)
        i = result.current("v1")
        assert isinstance(i, float)


class TestTransientResult:
    def test_rc_transient(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_lowpass.cir"))
        result = sim.run_transient(ckt, 0.1e-6, 50e-6)
        assert isinstance(result, neospice.TransientResult)
        assert isinstance(result.time, np.ndarray)
        assert result.time.dtype == np.float64
        assert len(result.time) > 10

    def test_voltage_returns_ndarray(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_lowpass.cir"))
        result = sim.run_transient(ckt, 0.1e-6, 50e-6)
        v = result.voltage("out")
        assert isinstance(v, np.ndarray)
        assert v.dtype == np.float64
        assert len(v) == len(result.time)

    def test_signal_names(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_lowpass.cir"))
        result = sim.run_transient(ckt, 0.1e-6, 50e-6)
        names = result.signal_names()
        assert isinstance(names, list)
        assert len(names) > 0

    def test_missing_node_raises_key_error(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_lowpass.cir"))
        result = sim.run_transient(ckt, 0.1e-6, 50e-6)
        try:
            result.voltage("nonexistent")
            assert False, "Should have raised"
        except KeyError:
            pass


class TestACResult:
    def test_rc_ac(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_ac.cir"))
        result = sim.run_ac(ckt, neospice.ACMode.DEC, 10, 100, 1e9)
        assert isinstance(result, neospice.ACResult)
        assert isinstance(result.frequency, np.ndarray)
        assert result.frequency.dtype == np.float64
        assert len(result.frequency) > 5

    def test_complex_voltage(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_ac.cir"))
        result = sim.run_ac(ckt, neospice.ACMode.DEC, 10, 100, 1e9)
        v = result.voltage("out")
        assert isinstance(v, np.ndarray)
        assert v.dtype == np.complex128
        assert len(v) == len(result.frequency)

    def test_magnitude_db(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_ac.cir"))
        result = sim.run_ac(ckt, neospice.ACMode.DEC, 10, 100, 1e9)
        db = result.magnitude_db("out")
        assert isinstance(db, np.ndarray)
        assert db.dtype == np.float64
        assert db[0] > db[-1]  # lowpass: gain drops at high freq

    def test_phase_deg(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_ac.cir"))
        result = sim.run_ac(ckt, neospice.ACMode.DEC, 10, 100, 1e9)
        ph = result.phase_deg("out")
        assert isinstance(ph, np.ndarray)
        assert ph.dtype == np.float64

    def test_missing_node_raises_key_error(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_ac.cir"))
        result = sim.run_ac(ckt, neospice.ACMode.DEC, 10, 100, 1e9)
        try:
            result.voltage("nonexistent")
            assert False, "Should have raised"
        except KeyError:
            pass


class TestNoiseResult:
    def test_rc_noise(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_lowpass_noise.cir"))
        result = sim.run_noise(ckt, "out", "v1", neospice.ACMode.DEC, 10, 100, 10e6)
        assert isinstance(result, neospice.NoiseResult)
        assert isinstance(result.frequency, np.ndarray)
        assert len(result.frequency) > 5
        assert isinstance(result.output_noise_density, np.ndarray)
        assert isinstance(result.input_noise_density, np.ndarray)

    def test_device_names(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_lowpass_noise.cir"))
        result = sim.run_noise(ckt, "out", "v1", neospice.ACMode.DEC, 10, 100, 10e6)
        names = result.device_names()
        assert isinstance(names, list)
        assert len(names) > 0

    def test_integrated_noise(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_lowpass_noise.cir"))
        result = sim.run_noise(ckt, "out", "v1", neospice.ACMode.DEC, 10, 100, 10e6)
        n = result.integrated_output_noise(100, 10e6)
        assert isinstance(n, float)
        assert n > 0


class TestDCSweepResult:
    def test_diode_sweep(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "diode_dc_sweep.cir"))
        p = neospice.DCSweepParam()
        p.source_name = "v1"
        p.start = -1.0
        p.stop = 1.0
        p.step = 0.01
        result = sim.run_dc_sweep(ckt, [p])
        assert isinstance(result, neospice.DCSweepResult)
        assert isinstance(result.sweep_values, np.ndarray)
        assert len(result.sweep_values) > 10
        v = result.voltage("out")
        assert isinstance(v, np.ndarray)
        assert len(v) == len(result.sweep_values)


class TestTFResult:
    def test_resistive_divider_tf(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "tf_resistive_divider.cir"))
        result = sim.run_tf(ckt, "v(out)", "v1")
        assert isinstance(result, neospice.TFResult)
        assert isinstance(result.transfer_function, float)
        assert isinstance(result.input_impedance, float)
        assert isinstance(result.output_impedance, float)
        assert result.status.converged


class TestSensResult:
    def test_failed_baseline_reports_failure(self):
        sim = neospice.Simulator()
        ckt = sim.parse("Conflict\nV1 out 0 1\nV2 out 0 2\nR1 out 0 1k\n.end\n")
        ckt.options.no_throw = True
        result = sim.run_sens(ckt, "v(out)")
        assert not result.status.converged
        assert not result.entries

    @pytest.mark.parametrize("no_throw", [False, True])
    def test_failed_perturbation_restores_circuit(self, no_throw):
        sim = neospice.Simulator()
        ckt = sim.parse("Fold\nV1 in 0 1\n"
                        "B1 out 0 I={v(out)^2+v(out)+10000*(v(in)-1)}\n.end\n")
        ckt.options.no_throw = no_throw
        if no_throw:
            result = sim.run_sens(ckt, "v(out)")
            assert not result.status.converged
            assert not result.entries
        else:
            with pytest.raises(RuntimeError, match="Sensitivity perturbation"):
                sim.run_sens(ckt, "v(out)")
        # Another DC solve verifies that the original source value survived.
        # The failed solve leaves CKTdiagGmin = 1e-12 (cktop.c:643), which
        # moves both voltages. ngspice 47 prints these values for the same
        # op, alter, op, alter, op sequence.
        restored = sim.run_dc(ckt)
        assert restored.status.converged
        assert restored.voltage("in") == pytest.approx(0.99999999999899991, abs=1e-15)
        assert restored.voltage("out") == pytest.approx(1.0000803740695119e-08, abs=1e-15)

    def test_divider_sensitivity(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "sens_divider.cir"))
        result = sim.run_sens(ckt, "v(out)")
        assert isinstance(result, neospice.SensResult)
        assert isinstance(result.output_value, float)
        assert abs(result.output_value - 5.0) < 0.1
        assert len(result.entries) > 0
        e = result.entries[0]
        assert hasattr(e, "element")
        assert hasattr(e, "sensitivity")
        assert hasattr(e, "normalized")

    def test_accessor_methods(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "sens_divider.cir"))
        result = sim.run_sens(ckt, "v(out)")
        names = result.signal_names()
        assert isinstance(names, list)
        assert len(names) > 0
        elem = names[0]
        s = result.sensitivity(elem)
        assert isinstance(s, float)
        ns = result.normalized_sensitivity(elem)
        assert isinstance(ns, float)
        entry = result.find(elem)
        assert entry.element == elem

    def test_missing_element_raises_key_error(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "sens_divider.cir"))
        result = sim.run_sens(ckt, "v(out)")
        try:
            result.sensitivity("nonexistent")
            assert False, "Should have raised"
        except KeyError:
            pass


class TestSimulationResult:
    def test_vdmos_noise(self):
        # ngspice 47: onoise_spectrum of the same deck, 1 kHz to 31.6 kHz.
        expected = [4.27048372719987e-11, 4.27048372715039e-11,
                    4.27048372665568e-11, 4.27048372170852e-11]
        sim = neospice.Simulator()
        result = sim.run(sim.load(os.path.join(CIRCUITS_DIR, "vdmos_nmos_noise.cir")))
        assert result.noise.output_noise_sqrt()[:4] == pytest.approx(expected, rel=1e-12)

    def test_run_returns_simulation_result(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        result = sim.run(ckt)
        assert isinstance(result, neospice.SimulationResult)
        assert result.analysis_type == "dc"
        assert result.dc is not None
        assert result.transient is None
        assert result.ac is None

    def test_run_ac_analysis_type(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "rc_ac.cir"))
        result = sim.run(ckt)
        assert result.analysis_type == "ac"
        assert result.ac is not None
        assert result.dc is None

    def test_measures_none_when_absent(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        result = sim.run(ckt)
        assert result.measures is None

    def test_step_none_when_absent(self):
        sim = neospice.Simulator()
        ckt = sim.load(os.path.join(CIRCUITS_DIR, "resistor_divider.cir"))
        result = sim.run(ckt)
        assert result.step is None


class TestConvenienceFunctions:
    def test_dc_from_file(self):
        path = os.path.join(CIRCUITS_DIR, "resistor_divider.cir")
        result = neospice.dc(path)
        assert isinstance(result, neospice.DCResult)
        assert abs(result.voltage("mid") - 5.0) < 0.01

    def test_dc_from_string(self):
        result = neospice.dc(
            "Divider\nV1 in 0 DC 10\nR1 in mid 1k\nR2 mid 0 1k\n.op\n.end\n"
        )
        assert isinstance(result, neospice.DCResult)
        assert abs(result.voltage("mid") - 5.0) < 0.01

    def test_ac(self):
        path = os.path.join(CIRCUITS_DIR, "rc_ac.cir")
        result = neospice.ac(path, mode="dec", npoints=10, fstart=100, fstop=1e9)
        assert isinstance(result, neospice.ACResult)
        assert len(result.frequency) > 5

    def test_ac_with_enum_mode(self):
        path = os.path.join(CIRCUITS_DIR, "rc_ac.cir")
        result = neospice.ac(
            path, mode=neospice.ACMode.DEC, npoints=10, fstart=100, fstop=1e9
        )
        assert isinstance(result, neospice.ACResult)

    def test_transient(self):
        path = os.path.join(CIRCUITS_DIR, "rc_lowpass.cir")
        result = neospice.transient(path, tstep=0.1e-6, tstop=50e-6)
        assert isinstance(result, neospice.TransientResult)
        assert len(result.time) > 10

    def test_noise(self):
        path = os.path.join(CIRCUITS_DIR, "rc_lowpass_noise.cir")
        result = neospice.noise(
            path, output="out", input_src="v1",
            mode="dec", npoints=10, fstart=100, fstop=10e6,
        )
        assert isinstance(result, neospice.NoiseResult)

    def test_dc_sweep(self):
        path = os.path.join(CIRCUITS_DIR, "diode_dc_sweep.cir")
        p = neospice.DCSweepParam()
        p.source_name = "v1"
        p.start = -1.0
        p.stop = 1.0
        p.step = 0.01
        result = neospice.dc_sweep(path, [p])
        assert isinstance(result, neospice.DCSweepResult)

    def test_tf(self):
        path = os.path.join(CIRCUITS_DIR, "tf_resistive_divider.cir")
        result = neospice.tf(path, output="v(out)", input_src="v1")
        assert isinstance(result, neospice.TFResult)

    def test_sens(self):
        path = os.path.join(CIRCUITS_DIR, "sens_divider.cir")
        result = neospice.sens(path, output="v(out)")
        assert isinstance(result, neospice.SensResult)

    def test_run(self):
        path = os.path.join(CIRCUITS_DIR, "resistor_divider.cir")
        result = neospice.run(path)
        assert isinstance(result, neospice.SimulationResult)
        assert result.analysis_type == "dc"

    def test_custom_options(self):
        path = os.path.join(CIRCUITS_DIR, "resistor_divider.cir")
        result = neospice.dc(path, reltol=1e-4)
        assert isinstance(result, neospice.DCResult)


class TestEndToEnd:
    def test_spec_example_parse_ac(self):
        """End-to-end test matching spec Section 8 example."""
        sim = neospice.Simulator()
        ckt = sim.parse("""Low-pass RC
V1 in 0 DC 0 AC 1
R1 in out 1k
C1 out 0 1n
.ac dec 100 1 1e9
.end
""")

        result = sim.run_ac(ckt, neospice.ACMode.DEC, 100, 1, 1e9)
        assert isinstance(result.frequency, np.ndarray)
        db = result.magnitude_db("out")
        assert isinstance(db, np.ndarray)
        # RC lowpass: -3dB at f = 1/(2*pi*R*C) ~ 159kHz
        # At 1 Hz gain should be ~0 dB, at 1 GHz should be very negative
        assert abs(db[0]) < 1.0   # near 0 dB at low freq
        assert db[-1] < -40       # well below 0 dB at high freq

    def test_version(self):
        assert hasattr(neospice, "__version__")
        assert neospice.__version__ == "0.3.1"


def test_threads_do_not_change_results():
    netlist = ["threads", "V1 in 0 PULSE(0 1 1u 1u 1u 5u 20u)", ".model d d is=1e-14 cjo=1p"]
    for k in range(1000):
        before = "in" if k % 50 == 0 else f"n{k - 1}"
        netlist += [f"R{k} {before} n{k} 100", f"C{k} n{k} 0 1p", f"D{k} n{k} 0 d"]
    netlist += [".tran 1u 10u", ".end"]
    waveforms = []
    for threads in (1, 4):
        circuit = neospice.Simulator().parse("\n".join(netlist))
        assert circuit.options.threads == 1
        circuit.options.threads = threads
        result = neospice.Simulator().run(circuit)
        waveforms.append(list(result.transient.voltage("n49")))
    assert waveforms[0] == waveforms[1]
