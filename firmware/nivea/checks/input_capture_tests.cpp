#include "input_capture.h"
#include <cassert>
#include <cstdio>

int main() {
    TouchCapture capture;
    GestureReader reader;
    Gesture g{};
    auto tap = [&](uint32_t start, bool sameView, bool safeTap) {
        capture.begin(reader);
        capture.sample(1, 540, 270, start);
        capture.sample(0, 0, 0, start + 80);
        capture.finish(reader, sameView, safeTap);
        return capture.take(start + 1780, g);
    };
    assert(tap(UINT32_MAX - 5, true, true));
    assert(g.kind == GestureKind::Tap && g.x == 540 && g.y == 270);
    assert(!capture.take(1800, g)); // never replay a second time
    assert(!tap(2000, false, true)); // failure, key edge or changed page
    assert(!tap(4000, true, false)); // stale controls

    capture.begin(reader);
    capture.sample(1, 90, 101, 6000);
    capture.sample(1, 212, 109, 6180);
    capture.sample(0, 0, 0, 6210);
    capture.finish(reader, true, false);
    assert(capture.take(7780, g) && g.kind == GestureKind::Right && g.x == 212 && g.y == 109);

    // A gesture can span a handover in either direction.
    reader.sample(1, 203, 390, 8000);
    capture.begin(reader);
    capture.sample(1, 203, 290, 8200);
    capture.finish(reader, true, true);
    assert(!capture.pending() && reader.sample(0, 0, 0, 8333).kind == GestureKind::Up);
    capture.begin(reader);
    capture.sample(1, 832, 317, 8500);
    capture.finish(reader, false, false);
    assert(reader.sample(0, 0, 0, 8599).kind == GestureKind::None);
    std::puts("PASS capture timestamp rollover, coordinates, once, stable controls, handover and cancel");

    capture.begin(reader);
    capture.sample(2, 30, 30, 9000);
    capture.sample(0, 0, 0, 9150);
    capture.sample(1, 30, 30, 9200);
    capture.sample(0, 0, 0, 9700); // stationary >450ms
    capture.finish(reader, true, true);
    assert(!capture.pending());
    capture.begin(reader);
    capture.sample(1, 50, 40, 10000);
    capture.sample(0, 0, 0, 10100);
    capture.sample(1, 100, 80, 10200);
    capture.sample(0, 0, 0, 10300);
    capture.finish(reader, true, true);
    assert(capture.take(10500, g) && g.x == 50 && !capture.pending());
    capture.begin(reader);
    capture.sample(1, 50, 40, 11000);
    capture.sample(0, 0, 0, 11100);
    capture.finish(reader, true, true);
    assert(!capture.take(13601, g) && !capture.pending());
    std::puts("PASS multi-touch, long contact, repeat tap and stale gesture suppression");
}
