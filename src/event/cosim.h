/* The interface between the d_cosim code model and the shared library it
 * loads. Binary compatible with ngspice 47 (include/ngspice/cosim.h and the
 * digital types of include/ngspice/cmtypes.h): a library that ngspice's
 * vlnggen or ghnggen scripts built runs in neospice unchanged, and a library
 * built with this header runs in ngspice 47. C and C++.
 *
 * The library defines Cosim_setup(), which fills in the port counts, `step`,
 * `in_fn` and, when needed, `cleanup`, `handle` and `method`.
 */
#ifndef NEOSPICE_EVENT_COSIM_H
#define NEOSPICE_EVENT_COSIM_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { ZERO, ONE, UNKNOWN } Digital_State_t;
typedef enum { STRONG, RESISTIVE, HI_IMPEDANCE, UNDETERMINED } Digital_Strength_t;

typedef struct {
    Digital_State_t state;
    Digital_Strength_t strength;
} Digital_t;

/* When step() is called: before each input and at the end of the time step
 * (Normal), only after an input change (After_input), or both. */
typedef enum { Normal, After_input, Both } Cosim_method;

struct co_info {
    /* Port counts, set by Cosim_setup(). */
    unsigned int in_count;
    unsigned int out_count;
    unsigned int inout_count;

    /* Optional. Called just before the library is unloaded. */
    void (*cleanup)(struct co_info*);
    /* Advances the co-simulation to `vtime`. It should stop when it produces
     * output and set `vtime` to the time of that output. */
    void (*step)(struct co_info*);
    /* A new value of input `bit` (inputs, then inouts). Out-of-range bits
     * must be ignored. */
    void (*in_fn)(struct co_info*, unsigned int bit, Digital_t*);
    /* Set by the simulator: the library reports a new value of output `bit`
     * (outputs, then inouts). */
    void (*out_fn)(struct co_info*, unsigned int bit, Digital_t*);

    void* handle;          /* Private to the library. */
    volatile double vtime; /* Time in the co-simulation. */
    Cosim_method method;

    /* The model parameters lib_args and sim_args. */
    unsigned int lib_argc;
    unsigned int sim_argc;
    const char* const* lib_argv;
    const char* const* sim_argv;

    /* Set by the simulator: opens another library with d_cosim's search. */
    void* (*dlopen_fn)(const char* name);
};

void Cosim_setup(struct co_info* pinfo);

#ifdef __cplusplus
}
#endif

#endif
