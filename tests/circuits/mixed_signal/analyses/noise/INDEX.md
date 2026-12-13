# Noise fixtures (task 6.4)

Event circuits with a `.noise` card. Goldens as for `ac/`; no warm run (the
noise-after-`.dc` case is `order/order_dc_noise`). Default invocation.

| Deck | Behaviour covered | Verified in the golden |
|---|---|---|
| noise_dac_rn | dac_bridge (input from d_pullup) in a resistor network (`noisean.c:171-182,216-217`, D6: no event noise source) | `noise_op` rc 0, 11 `noise_point`, plots "Noise Spectral Density Curves" (11 points) and "Integrated Noise" (1) |
| noise_adc_dac_loop | adc, inverter, dac loop around the noise node | `noise_op` rc 0, two alternations, 7 `noise_point` |
