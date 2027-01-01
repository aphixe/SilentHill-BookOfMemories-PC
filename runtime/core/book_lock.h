#pragma once
/* Drop the synthetic L press until the native target clears, then
 * let the game make a fresh query with its current eligibility rules. */
enum { BOOK_OFF, BOOK_ACQUIRE, BOOK_LOCKED, BOOK_RELEASE_FOR_NEXT, BOOK_NEXT };
