#include <assert.h>
#include "../../runtime/ui/book_adaptive.h"

int main(void) {
    BookAdaptive a = {.ceiling=6, .current=6};
    assert(!book_scale_sample(&a,6,60,1)); /* texture spike */
    assert(!book_scale_sample(&a,6,60,50));
    assert(!book_scale_sample(&a,6,0,0)); /* idle breaks the streak */
    assert(!book_scale_sample(&a,6,25,22));
    assert(book_scale_sample(&a,6,11,10)==5);
    for (int i=0; i<5; i++) assert(!book_scale_sample(&a,5,10,9));
    assert(book_scale_sample(&a,5,10,9)==4);
    for (int i=0; i<33; i++) assert(!book_scale_sample(&a,4,60,0));
    assert(book_scale_sample(&a,4,60,0)==5);
    assert(!book_scale_sample(&a,3,60,0) && !a.ceiling);
    a = (BookAdaptive){.ceiling=2, .current=2};
    for (int i=0; i<100; ++i) assert(!book_scale_sample(&a,2,15,14));
    a = (BookAdaptive){.ceiling=6, .current=6};
    for (int i=0; i<100; ++i) assert(!book_scale_sample(&a,6,60,0));
}
