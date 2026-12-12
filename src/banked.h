/* spa-gg: SDCC's __banked for the PC's build (tools/host_test.py), which has no banks: a function so marked runs
   in a code bank of its own (slot 1, paged in by the call), as spa's decompiled C and the port's modules that are
   not the frame interrupt's (tools/build.py's PORT_BANKED) */
#ifndef BANKED_H
#define BANKED_H
#ifndef __SDCC
#define __banked
#endif
#endif
