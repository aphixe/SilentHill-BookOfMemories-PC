/* cc dev/sh-bom/test_present.c -o test_present */
#include "../../runtime/ui/present_pacing.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    const uint64_t period = 16667;
    PresentPacing p = { .start = 100000 };
    assert(!present_finished(&p, 101000, 200, 800));
    assert(present_waiting(&p, 116666, period));
    assert(!present_waiting(&p, 116667, period));
    /* Model the reported 57 Hz window. With a start-based deadline the
     * next duplicate is already due before the thread releases the lock. */
    for (int i = 0; i < 120; ++i) {
        uint64_t end = p.start + 17500;
        assert(present_finished(&p, end, i % 2 ? 17500 : 0, i % 2 ? 0 : 17500));
        assert(present_waiting(&p, end, period));
        assert(present_waiting(&p, end + 33333, period));
        assert(!present_waiting(&p, end + 33334, period));
        assert(present_waiting(&p, end + 17000, 8333));
        p.start = end + 33334;
    }
    assert(!present_finished(&p, p.start + 1200, 1000, 200));
    assert(!present_waiting(&p, p.start + period, period));
    /* A slow sweep or record can starve the renderer even with a fast submit. */
    assert(present_finished(&p, p.start + 17500, 200, 17000 + 300));
    assert(present_waiting(&p, p.start + 17501, 6944));
    /* A long time spent waiting for the renderer itself needs no extra delay. */
    assert(!present_finished(&p, p.start + 22000, 100, 300));
    assert(!present_waiting(&p, p.start + 22001, period));
    puts("Fast path, 120 delayed acquires/submits, and recovery passed.");
}
