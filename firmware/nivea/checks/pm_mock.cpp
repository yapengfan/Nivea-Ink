// Standalone integration harness. Place a byte-exact copy of sleep_guard.cpp and .h beside this file.
// Local SDK include stubs are empty. Build in isolation with the host toolchain.
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#define NIVEA_AUTO_PM 1
#define CONFIG_IDF_TARGET_ESP32S3 1
#define CONFIG_PM_ENABLE 1
#define CONFIG_PM_PROFILING 1
#define CONFIG_FREERTOS_USE_TICKLESS_IDLE 1
#define CONFIG_BT_CTRL_MODEM_SLEEP 1
#define CONFIG_BT_CTRL_LPCLK_SEL_MAIN_XTAL 1
#define CONFIG_BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP 1
#define CONFIG_BT_CTRL_SLEEP_MODE_EFF 1
#define CONFIG_PM_DFS_INIT_AUTO 0
#define ESP_OK 0
#define ESP_ERROR_CHECK(x) assert((x)==0)
#define IRAM_ATTR
#define _READ_WRITE_BUFSIZE_TYPE int
#define ESP_SLEEP_WAKEUP_GPIO 1
#define ESP_SLEEP_WAKEUP_TIMER 2
using esp_err_t=int;
constexpr int ESP_PM_NO_LIGHT_SLEEP=0, ESP_PM_CPU_FREQ_MAX=1;
using esp_pm_lock_handle_t=int*;
int locks[2],mask=4,clockMHz=240;
int64_t nowUs=0;
bool irq=false,plug=false,expectedSleep=false,failSleep=false,failConfig=false,epd=false;
struct esp_pm_config_esp32s3_t {int hi,lo;bool light;};
int esp_pm_lock_create(int type,int,const char*,int **p){*p=&locks[type];return 0;}
int esp_pm_lock_delete(int *p){assert(!*p);return 0;}
int esp_pm_lock_acquire(int *p){assert(p&&!*p);++*p;return 0;}
int esp_pm_lock_release(int *p){assert(p&&*p==1);--*p;return 0;}
int esp_sleep_enable_gpio_wakeup(){mask|=1;return 0;}
int esp_sleep_disable_wakeup_source(int k){assert(mask&k);mask&=~k;return 0;}
int esp_pm_configure(const esp_pm_config_esp32s3_t *cfg){assert(cfg->hi==240&&cfg->lo==80&&cfg->light&&locks[0]);return int(failConfig);}
int getCpuFrequencyMhz(){return clockMHz;}
int64_t esp_timer_get_time(){return nowUs;}
struct {void println(const char*){} void printf(const char*,...){}
int write(const uint8_t*,int n){return n;} operator bool(){return false;}} Serial;
namespace HWCDC {bool isPlugged(){return plug;}}
template<typename...T> FILE *funopen(T...){return nullptr;}
void esp_pm_dump_locks(FILE*){}
bool epd_supply_enabled(){return epd;}
namespace Input {
bool armLightWake(){assert(locks[0]==1&&!irq);return irq=true;}
void disarmLightWake(){assert(locks[0]==1&&irq);irq=false;}
}
extern "C" int __real_esp_light_sleep_start(){mask|=2;nowUs+=19000;return int(failSleep);}
extern "C" int __wrap_esp_light_sleep_start();
#define RTC_GPIO_TRIG_EN 4
#define RTC_TIMER_TRIG_EN 8
#define RTC_BT_TRIG_EN 1024
unsigned rawWake=8;
unsigned rtc_cntl_ll_get_wakeup_cause(){return rawWake;}
namespace LoopWake {
bool wait(uint32_t ms){
    assert(ms==20);
    if(expectedSleep) {assert(irq&&!locks[0]&&!locks[1]&&(mask&1)); __wrap_esp_light_sleep_start();}
    else assert(!irq);
    return false;
}}
#include "sleep_guard.cpp"
int main(int argc,char **argv){
    assert(argc==2);
    failConfig=!strcmp(argv[1],"fallback");
    AutoSleep::begin();
    if(failConfig){assert(!configured&&!locks[0]&&!locks[1]&&mask==4);AutoSleep::waitForWork(20);
        clockMHz=80;assert(!AutoSleep::requestFast(true));puts("PASS PM failure inhibits sleep and vetoes 80 MHz panel");return 0;}
    assert(configured&&mask==5&&locks[0]);
    assert(AutoSleep::requestFast(true)&&AutoSleep::requestFast(true)&&locks[1]==1);
    AutoSleep::waitForWork(20);assert(AutoSleep::requestFast(false)&&!locks[1]);
    AutoSleep::setInteractive(true);AutoSleep::waitForWork(20);AutoSleep::setInteractive(false);
    plug=true;AutoSleep::waitForWork(20);plug=false;epd=true;AutoSleep::waitForWork(20);epd=false;
    assert(supplyBlocked==1&&usbBlocked==1&&!allowed);
    if(strcmp(argv[1],"nosleep")){
        expectedSleep=true;failSleep=!strcmp(argv[1],"reject");AutoSleep::waitForWork(20);
        assert(!irq&&mask==7&&locks[0]==1&&allowed==1);
        assert(slept==unsigned(!failSleep)&&rejected==unsigned(failSleep)&&sleptUs==(failSleep?0:19000));
    }
    if (expectedSleep && !failSleep) {
        assert(causes[0]==1 && durations[1]==1 && longestUs==19000);
        rawWake=4;AutoSleep::waitForWork(20);
        rawWake=1024;AutoSleep::waitForWork(20);
        rawWake=12;AutoSleep::waitForWork(20);
        assert(causes[1]==1 && causes[2]==1 && causes[3]==1 && durations[1]==4 && sleptUs==76000);
    }
    AutoSleep::shutdown();
    assert(mask==4&&deep&&locks[0]&&!locks[1]);
    expectedSleep=false;AutoSleep::waitForWork(20);assert(!irq);
    printf("PASS %s: IRQ and MAX lock ordering, USB, supply, manual shutdown removes GPIO and transient TIMER only\n",argv[1]);
}
