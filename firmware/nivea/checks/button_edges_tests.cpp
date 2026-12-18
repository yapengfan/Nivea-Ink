#include "../src/power_button.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using P = PowerButton;
struct Keys {
    P key;
    ButtonEdges edges;
    Keys() {
        key.reset(false, 0);
        assert(key.update(false, 35) == P::None);
    }
    void irq(uint32_t at, bool down) { assert(edges.push(at, down)); }
    P::Action poll(uint32_t now, bool down) {
        assert(!edges.overflowed());
        ButtonEdges::Burst b;
        while (edges.pop(b)) {
            auto action = key.replay(b.first, b.last, b.down, b.toggled);
            if (action != P::None) return action;
        }
        return key.update(down, now);
    }
};
int main() {
    {
        Keys press;
        press.irq(100,true);
        assert(press.poll(100,true)==P::None);
        assert(press.key.nextWaitMs(100)==35);
        assert(press.poll(135,true)==P::None);
        assert(press.key.nextWaitMs(135)==1965);
        press.irq(500,false);
        assert(press.poll(500,false)==P::None);
        assert(press.key.nextWaitMs(500)==35);
        assert(press.poll(535,false)==P::Section);
        assert(press.key.nextWaitMs(535)==UINT32_MAX);
    }
    // Representative release storms with measured counts, not a raw IRQ trace.
    for (bool blocked : {false, true}) {
        Keys k;
        k.irq(23465, true);
        if (!blocked) assert(k.poll(23993, true) == P::None);
        for (unsigned i=0; i<140; ++i) k.irq(24184, true);
        for (unsigned i=0; i<44; ++i) k.irq(24186, false);
        assert(k.poll(26064, false) == P::Section);
        assert(k.poll(26105, false) == P::None);
    }
    for (unsigned cadence : {0u, 1u, 7u, 21u, 70u, 900u}) {
        Keys k;
        k.irq(35213, true);
        assert(k.poll(35248, true) == P::None);
        for (unsigned i=0; i<401; ++i) {
            const auto t = 35600 + i/180;
            k.irq(t, i%2 != 0);
            if (cadence && i%cadence==0) assert(k.poll(t, i%2 != 0) == P::None);
        }
        assert(k.poll(35636, false) == P::None);
        assert(k.poll(35637, false) == P::Section);
        assert(k.poll(38000, false) == P::None);
    }
    {
        // Two real flips in the same millisecond still restart debounce.
        Keys a;
        a.irq(100,true);
        assert(a.poll(150,true)==P::None);
        a.irq(1000,false);
        assert(a.poll(1000,false)==P::None);
        a.irq(1020,true);
        a.irq(1020,false);
        assert(a.poll(1035,false)==P::None);
        assert(a.poll(1055,false)==P::Section);
    }
    for (unsigned duration : {1u,34u,35u,500u,1999u,2000u,2500u}) {
        Keys k;
        const uint32_t t = 0xffffff80u;
        k.irq(t,true);
        k.irq(t+duration,false);
        assert(k.poll(t+3000,false) == (duration<35 ? P::None : duration<2000 ? P::Section : P::Shutdown));
        assert(k.poll(t+3100,false)==P::None);
    }
    Keys k;
    for (unsigned i=0; i<5; ++i) {
        k.irq(100+200*i,true);
        k.irq(200+200*i,false);
    }
    for (unsigned i=0; i<5; ++i) assert(k.poll(1500,false)==P::Section);
    assert(k.poll(1500,false)==P::None);
    k.irq(2000,true);
    assert(k.poll(3999,true)==P::None);
    assert(k.poll(4000,true)==P::Shutdown);
    assert(k.poll(5000,true)==P::None);
    k.irq(5100,false);
    assert(k.poll(5200,false)==P::None);
    k.key.reset(true,5300);
    assert(k.poll(8400,true)==P::None);
    k.irq(8500,false);
    assert(k.poll(8535,false)==P::None);
    k.irq(8600,true);
    k.irq(8800,false);
    assert(k.poll(9000,false)==P::Section);
    ReleaseGuard release(0);
    assert(!release.ready(true,30) && !release.ready(false,109) && release.ready(false,110));
    for(unsigned i=0;i<ButtonEdges::Capacity;++i) k.irq(10000+40*i,i%2==0);
    assert(!k.edges.push(12000,true) && k.edges.overflowed());
    k.edges.clear();
    assert(!k.edges.pending() && !k.edges.overflowed());
    std::puts("PASS GPIO21 release storms, blocked EPD, debounce, rollover, distinct presses, shutdown and wake guard");
}
