#pragma once
#include <cstdio>
#include <cstdint>
#include <cstring>
struct TestSerial {
    void begin(int){}
    void println(const char *s){std::puts(s);}
    template<class... Args> void printf(const char *fmt,Args... args){std::printf(fmt,args...);}
};
extern TestSerial Serial;
struct TestEsp {
    uint32_t getFlashChipSize() const { return 16u * 1024 * 1024; }
    uint32_t getPsramSize() const { return 8u * 1024 * 1024; }
};
extern TestEsp ESP;
uint32_t millis();
void delay(unsigned);
bool psramFound();
void *ps_malloc(size_t);
