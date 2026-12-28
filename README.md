
# SAMSON TTS engine

Naming is a bow to the original SAM.
See https://en.wikipedia.org/wiki/Software_Automatic_Mouth

This is a re-implementation of the algorithm, which consists of the NRL reciter
(see reciter.c for more information), the rendering code (render.c), the core
module (samson.c), and the CLI frontend (main.c).

Some trivial parts, such as CLI frontend code, table data, and comments, are
borrowed from a reverse-engineered implementation available from here:
https://github.com/s-macke/SAM
Such sections are clearly marked in the source code.

While it is close, SAMSON is still not a 100% reproduction of the original
code or algorithm. The s-macke/SAM version (or the original retro references)
suffer from some limitations and bugs that are not present in this
implementation. However, there are several shortcomings in this implementation
as well which have yet to be fixed.

Therefore, this codebase independently re-implements the functionality of
the reference system(s) with the goal of maintaining compatibility.


Old speech synthesizers, like Klatt-style synthesizers, Dr. Sbaitso, Mikropuhe,
and of course SAM, have been very inspirational. As a bit of a clunky segue,
we are releasing the SAMSON code to celebrate the release of our musical album
titled "Elekthroan", which is the result of combining technological and musical
interests. SAMSON is featured in the final "no overflow" track.
At the time of writing, the album is available from the web page
https://mustVroom.com (or alternatively https://mustVroom.bandcamp.com).
If you want to show your support for this work, you can buy a copy of the
album, or listen to it on one of the streaming services. And perhaps tell your
friends about the album or this code release. Thank you!


Copyright 2026 mustVroom [mustVroom.com domain holder at start of year 2026]

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
