// SPDX-License-Identifier: GPL-2.0-only
// REDRIX one-shot FPMCU identity probe. Register definitions and sequences
// derived from ChromeOS 6.12 intel-lpss{,-pci}.c and spi-pxa2xx.c
// (Intel Corporation, Stephen Street), and coreboot's Intel GSPI driver.
#if !defined(__x86_64__)
#error RedrixFingerprint requires Intel x86_64 PCI MMIO
#endif
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/acpi/IOACPIPlatformDevice.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/pwr_mgt/IOPM.h>
#include <kern/clock.h>
#include <libkern/libkern.h>
#include "rx_fp_protocol.h"

namespace {
constexpr uint32_t PciID = 0x51ab8086, TargetHz = 1000000;
constexpr uint64_t PowerWaitUs = 1500000, DetectionUs = 1200000, CleanupUs = 5000;

uint64_t nowUs(void * = nullptr) {
    uint64_t ticks, ns;
    clock_get_uptime(&ticks);
    absolutetime_to_nanoseconds(ticks, &ns);
    return ns / 1000;
}
uint64_t earlier(uint64_t a, uint64_t b) { return a < b ? a : b; }

bool targetPCI(IOPCIDevice *pci) {
    return pci && pci->getBusNumber() == 0 && pci->getDeviceNumber() == 0x1e &&
           pci->getFunctionNumber() == 3 && pci->configRead32(0) == PciID;
}

// Translate the verified IOACPIPlane path to a rooted ACPI NameString for _CRS.
// Registry locations (@...) are not part of a NameSeg. The root is not a NameSeg.
bool aslPath(const char *path, char (&out)[128]) {
    static const char prefix[] = "IOACPIPlane:/";
    if (strncmp(path, prefix, sizeof(prefix) - 1)) return false;
    path += sizeof(prefix) - 1;
    size_t used = 0;
    out[used++] = '\\';
    while (*path) {
        const char *begin = path;
        while (*path && *path != '/' && *path != '@') {
            if (!(*path == '_' || (*path >= 'A' && *path <= 'Z') ||
                  (path != begin && *path >= '0' && *path <= '9'))) return false;
            ++path;
        }
        size_t n = static_cast<size_t>(path - begin);
        if (!n || n > 4 || used + n + 1 >= sizeof(out)) return false;
        memcpy(out + used, begin, n);
        used += n;
        if (*path == '@') while (*path && *path != '/') ++path;
        if (*path == '/') {
            if (!*++path) return false;
            out[used++] = '.';
        }
    }
    out[used] = 0;
    return used > 1;
}

bool isString(const OSObject *obj, const char *expected) {
    const OSString *s = OSDynamicCast(OSString, obj);
    return s && s->isEqualTo(expected);
}

bool hasCompatible(OSObject *obj) {
    // ACPI Device Properties UUID daffd814-6eba-4d8c-8a91-bc9bbf4aa301.
    static const uint8_t uuid[] = {0x14,0xd8,0xff,0xda,0xba,0x6e,0x8c,0x4d,
                                   0x8a,0x91,0xbc,0x9b,0xbf,0x4a,0xa3,0x01};
    const char *compatible = "google,cros-ec-spi";
    OSArray *dsd = OSDynamicCast(OSArray, obj);
    if (!dsd || (dsd->getCount() & 1)) return false;
    bool found = false;
    for (unsigned i = 0; i < dsd->getCount(); i += 2) {
        OSData *id = OSDynamicCast(OSData, dsd->getObject(i));
        if (!id || id->getLength() != sizeof(uuid)) return false;
        if (memcmp(id->getBytesNoCopy(), uuid, sizeof(uuid))) continue;
        OSArray *props = OSDynamicCast(OSArray, dsd->getObject(i + 1));
        if (!props) return false;
        for (unsigned j = 0; j < props->getCount(); ++j) {
            OSArray *kv = OSDynamicCast(OSArray, props->getObject(j));
            if (!kv || kv->getCount() != 2) return false;
            if (!isString(kv->getObject(0), "compatible")) continue;
            if (found) return false;
            OSObject *value = kv->getObject(1);
            OSArray *list = OSDynamicCast(OSArray, value);
            found = isString(list ? list->getObject(0) : value, compatible);
            if (!found) return false;
        }
    }
    return found;
}

bool correctChild(IOACPIPlatformDevice *child, const char *parent) {
    UInt64 uid, sta;
    if (child->evaluateInteger("_UID", &uid) != kIOReturnSuccess || uid != 1 ||
        child->evaluateInteger("_STA", &sta) != kIOReturnSuccess || (sta & 0xb) != 0xb ||
        child->validateObject("_PR0") != kIOReturnSuccess ||
        !child->hasACPIPowerStateSupport(kIOACPIDevicePowerStateD0)) return false;
    OSObject *value = nullptr;
    bool match = child->evaluateObject("_HID", &value) == kIOReturnSuccess &&
                 isString(value, "PRP0001");
    OSSafeReleaseNULL(value);
    if (!match) return false;
    match = child->evaluateObject("_DSD", &value) == kIOReturnSuccess && hasCompatible(value);
    OSSafeReleaseNULL(value);
    if (!match) return false;
    IOReturn rc = child->evaluateObject("_CRS", &value);
    OSData *buffer = OSDynamicCast(OSData, value);
    uint32_t hz = 0;
    match = rc == kIOReturnSuccess && buffer &&
            !rx_fp_crs(static_cast<const uint8_t *>(buffer->getBytesNoCopy()),
                       buffer->getLength(), parent, &hz) && hz == TargetHz;
    OSSafeReleaseNULL(value);
    return match;
}

// Only the namespace companion referenced by this PCI function is eligible.
IOACPIPlatformDevice *copyChild(IOPCIDevice *pci) {
    if (!targetPCI(pci)) return nullptr;
    OSObject *prop = pci->copyProperty("acpi-path");
    OSString *path = OSDynamicCast(OSString, prop);
    char parent[128];
    IORegistryEntry *entry = path && aslPath(path->getCStringNoCopy(), parent) ?
                             IORegistryEntry::fromPath(path->getCStringNoCopy()) : nullptr;
    OSSafeReleaseNULL(prop);
    IOACPIPlatformDevice *host = OSDynamicCast(IOACPIPlatformDevice, entry);
    UInt64 adr = 0;
    OSIterator *it = nullptr;
    if (host && !strcmp(host->getName(gIOACPIPlane), "SPI1") &&
        host->evaluateInteger("_ADR", &adr) == kIOReturnSuccess && adr == 0x001e0003)
        it = host->getChildIterator(gIOACPIPlane);
    IOACPIPlatformDevice *found = nullptr;
    if (it) {
        while (OSObject *obj = it->getNextObject()) {
            auto child = OSDynamicCast(IOACPIPlatformDevice, obj);
            if (!child || strcmp(child->getName(gIOACPIPlane), "CRFP")) continue;
            if (found || !correctChild(child, parent)) { OSSafeReleaseNULL(found); break; }
            found = child;
            found->retain();
        }
        if (!it->isValid()) OSSafeReleaseNULL(found);
        it->release();
    }
    OSSafeReleaseNULL(entry);
    return found;
}

// 51AB selects tgl_spi_info / LPSS_CNL_SSP. Offsets from PCI BAR0.
enum : unsigned {
    CR0=0x00, CR1=0x04, SR=0x08, DR=0x10, Timeout=0x28, TxFifo=0x44,
    Clock=0x200, Reset=0x204, CS=0x224, ClockGate=0x238, Caps=0x2fc
};
constexpr uint32_t SSE=1u<<7, EDSS=1u<<20, MaskFaultIRQs=3u<<22, Loopback=1u<<2;
constexpr uint32_t TxRoom=1u<<2, RxReady=1u<<3, Busy=1u<<4;
constexpr uint32_t Faults=(1u<<7)|(1u<<21)|(1u<<23); // ROR, TUR, BCE
constexpr uint32_t Sticky=Faults|(1u<<18)|(1u<<19);   // plus PINT, TINT (W1C)
constexpr uint32_t IrqDmaCR1=3u|(15u<<18)|(1u<<29);
constexpr uint32_t SoftwareCS=1, Released=2, SelectMask=3u<<8, IdleHigh=1u<<12;
constexpr uint32_t Update=1u<<31, UnityClock=(1u<<16)|(1u<<1)|1u;
constexpr uint32_t SpiAndCS0Mask=(15u<<4)|(1u<<9), SpiAndCS0=(2u<<4)|(1u<<9);

struct Permission {
    unsigned power = 0, stopping = 0, parentTransitions = 0;
    bool enabled() const {
        return __atomic_load_n(&power, __ATOMIC_ACQUIRE) &&
               !__atomic_load_n(&stopping, __ATOMIC_ACQUIRE) &&
               !__atomic_load_n(&parentTransitions, __ATOMIC_ACQUIRE);
    }
};

// Exists only while the power callback fence and both exclusive opens are held.
class Pio {
public:
    Pio(IOPCIDevice *device, const Permission &permit, uint64_t end)
        : pci(device), permit(permit), end(end) {}
    IOReturn prepare();
    IOReturn restore();
    int identify(rx_fp_info &info, uint32_t &bootRetries);
    int readCapabilities(rx_fp_capabilities &caps);
    uint32_t referenceHz = 0, lastStatus = 0;
    IOReturn ioError = kIOReturnSuccess;
    const char *stage = "bar0";
private:
    IOPCIDevice *pci;
    const Permission &permit;
    const uint64_t end;
    IOMemoryMap *map = nullptr;
    volatile uint32_t *regs = nullptr;
    uint32_t oldReset=0, oldClock=0, oldGate=0, oldCS=0, oldCR0=0, oldCR1=0, oldTO=0, idleCS=0;
    bool addedDecode=false, releasedReset=false, configured=false, selected=false;
    uint64_t packetEnd=0;

    uint32_t rd(unsigned off) const { return regs[off / 4]; }
    void wr(unsigned off, uint32_t val) { regs[off / 4] = val; OSSynchronizeIO(); }
    bool program(unsigned off, uint32_t val, uint32_t mask=UINT32_MAX) {
        wr(off, val);
        return (rd(off) & mask) == (val & mask);
    }
    IOReturn limit(uint64_t deadline) const {
        if (!permit.enabled()) return kIOReturnAborted;
        return nowUs() >= earlier(end, deadline) ? kIOReturnTimeout : kIOReturnSuccess;
    }
    IOReturn waitStatus(uint32_t mask, uint32_t bits, uint64_t deadline);
    bool clock(uint32_t value);
    IOReturn sampleClock(uint32_t &measured);
    IOReturn setCS(bool active);
    IOReturn exchange(uint8_t tx, uint8_t *rx, uint64_t deadline);
    static int selectCB(void *ctx, int active);
    static int exchangeCB(void *ctx, uint8_t tx, uint8_t *rx, uint64_t deadline);
    static void delayCB(void *ctx, uint32_t us);
};

IOReturn Pio::waitStatus(uint32_t mask, uint32_t bits, uint64_t deadline) {
    for (;;) {
        IOReturn rc = limit(deadline);
        if (rc) return rc;
        lastStatus = rd(SR);
        if (lastStatus == UINT32_MAX) return kIOReturnNoDevice;
        if (lastStatus & Faults) return kIOReturnIOError;
        if ((lastStatus & mask) == bits) return limit(deadline);
        IODelay(1);
    }
}

bool Pio::clock(uint32_t value) {
    wr(Clock, value & ~Update);
    (void)rd(Clock);
    wr(Clock, value | Update);
    (void)rd(Clock);
    IODelay(10); // coreboot's M/N update settling time
    if (!(value & Update)) wr(Clock, value);
    return ((rd(Clock) ^ value) & ~Update) == 0;
}

// ChromeOS 51ab uses a 100 MHz root. Brya's Alder Lake coreboot Kconfig
// specifies 120 MHz. Time a single internal 32-bit frame at /4096 with CS
// held inactive. Bracket the final RX edge: a preemption can widen this
// interval, but cannot turn a 120 MHz transfer into a valid 100 MHz sample.
IOReturn Pio::sampleClock(uint32_t &measured) {
    measured = 0;
    const uint32_t marker = 0xa35c9e17;
    uint64_t deadline = earlier(end, nowUs() + 5000);
    IOReturn rc = waitStatus(Busy | RxReady | TxRoom, TxRoom, deadline);
    if (rc) return rc;
    uint64_t start = nowUs();
    wr(DR, marker);
    (void)rd(SR); // flush posted TX write before taking the upper start bound
    uint64_t posted = nowUs(), lastEmpty = start;
    for (;;) {
        uint64_t before = nowUs();
        if ((rc = limit(deadline))) return rc;
        lastStatus = rd(SR);
        uint64_t after = nowUs();
        if (lastStatus == UINT32_MAX || (lastStatus & Faults)) return kIOReturnIOError;
        if (lastStatus & RxReady) {
            if (rd(DR) != marker) return kIOReturnIOError;
            uint64_t low = lastEmpty > posted ? lastEmpty - posted : 0, high = after - start;
            if (low >= 1030 && high <= 1155) measured = 120000000;
            if (low >= 1240 && high <= 1380) measured = 100000000;
            return waitStatus(Busy, 0, deadline);
        }
        lastEmpty = before;
        IODelay(2);
    }
}

IOReturn Pio::prepare() {
    if (!targetPCI(pci) || !permit.enabled()) return kIOReturnNoDevice;
    const uint32_t bar = pci->configRead32(kIOPCIConfigBaseAddress0);
    if (bar == UINT32_MAX || (bar & 1) || ((bar & 6) != 0 && (bar & 6) != 4))
        return kIOReturnUnsupported;
    uint64_t pa = bar & ~UINT64_C(15);
    if (bar & 4) pa |= uint64_t(pci->configRead32(kIOPCIConfigBaseAddress1)) << 32;
    map = pci->mapDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0, kIOMapInhibitCache);
    if (!pa || !map || !map->getVirtualAddress() || map->getLength() < Caps + 4 ||
        map->getPhysicalAddress() != pa) return kIOReturnNoResources;
    uint16_t command = pci->configRead16(kIOPCIConfigCommand);
    if (command == UINT16_MAX) return kIOReturnNoDevice;
    if (!(command & kIOPCICommandMemorySpace)) {
        addedDecode = true;
        pci->configWrite16(kIOPCIConfigCommand, command | kIOPCICommandMemorySpace);
        command = pci->configRead16(kIOPCIConfigCommand);
        if (command == UINT16_MAX || !(command & kIOPCICommandMemorySpace)) return kIOReturnIOError;
    }
    regs = reinterpret_cast<volatile uint32_t *>(map->getVirtualAddress());
    stage = "lpss-capabilities";
    if ((rd(Caps) & SpiAndCS0Mask) != SpiAndCS0) return kIOReturnUnsupported;
    oldReset = rd(Reset); oldClock = rd(Clock); oldGate = rd(ClockGate); oldCS = rd(CS);
    if (oldReset == UINT32_MAX || oldClock == UINT32_MAX || oldGate == UINT32_MAX ||
        oldCS == UINT32_MAX) return kIOReturnNoDevice;
    // A previously asserted software CS is an outstanding owner's transfer.
    if ((oldCS & (SoftwareCS | Released)) == SoftwareCS) return kIOReturnBusy;
    stage = "controller-idle";
    if ((oldReset & 3) != 3) {
        releasedReset = true;
        if (!program(Reset, oldReset | 3, 3)) return kIOReturnIOError;
    }
    oldCR0 = rd(CR0); oldCR1 = rd(CR1); oldTO = rd(Timeout); lastStatus = rd(SR);
    if (oldCR0 == UINT32_MAX || oldCR1 == UINT32_MAX || oldTO == UINT32_MAX ||
        lastStatus == UINT32_MAX) return kIOReturnNoDevice;
    if ((lastStatus & (Busy | RxReady | Sticky)) || (rd(TxFifo) & (0x3fu << 16)) ||
        (oldCR1 & IrqDmaCR1)) return kIOReturnBusy;

    configured = true;
    idleCS = (oldCS & ~SelectMask) | IdleHigh | Released | SoftwareCS;
    // Force the CNL CS clock on while owned (spi-pxa2xx cs_clk_stays_gated).
    // V2 bit 12 is CS0's inactive level. Bit 1 = 0 asserts, 1 releases.
    if (!program(ClockGate, oldGate | 3, 3) || !program(CS, idleCS) ||
        !program(CR0, oldCR0 & ~SSE) || !clock(UnityClock | Update) ||
        !program(Timeout, 0)) return kIOReturnIOError;
    IODelay(1); // at least two SSP reference cycles after selecting CS0
    stage = "reference-clock";
    const uint32_t slow32 = MaskFaultIRQs | (4095u << 8) | EDSS | 15u;
    if (!program(CR1, Loopback) || !program(CR0, slow32 | SSE)) return kIOReturnIOError;
    unsigned votes = 0;
    for (unsigned i = 0; i < 4 && votes < 2; ++i) {
        uint32_t sample = 0;
        IOReturn rc = sampleClock(sample);
        if (rc) return rc;
        if (!sample) continue;
        if (votes && sample != referenceHz) return kIOReturnUnsupportedMode;
        referenceHz = sample;
        ++votes;
    }
    if (votes != 2) { referenceHz = 0; return kIOReturnUnsupportedMode; }
    stage = "spi-configuration";
    // Motorola host, SCLK idle low, first edge, separate TX/RX, eight bits.
    // Poll TNF/RNE directly. No DMA, IRQ, FIFO thresholds or bus mastering needed.
    const uint32_t mode0 = MaskFaultIRQs | ((referenceHz / TargetHz - 1) << 8) | 7u;
    if (!program(CR0, slow32) || !program(CR1, 0) || !program(CR0, mode0 | SSE))
        return kIOReturnIOError;
    return waitStatus(Busy | RxReady | TxRoom, TxRoom, end);
}

IOReturn Pio::setCS(bool active) {
    if (active) {
        if (selected) return kIOReturnBusy;
        packetEnd = earlier(end, nowUs() + 200000);
        IOReturn rc = waitStatus(Busy | RxReady | TxRoom, TxRoom, packetEnd);
        if (rc) return rc;
        selected = true; // cleanup also handles failed write readback
        return program(CS, idleCS & ~Released) ? kIOReturnSuccess : kIOReturnIOError;
    }
    if (!selected) return kIOReturnSuccess;
    // Observe the last clock edge before releasing CS. On a deadline or
    // power cancellation release it even if a shifter has stopped responding.
    uint32_t sr = rd(SR);
    if (sr == UINT32_MAX) return kIOReturnNoDevice;
    IOReturn rc = (sr & Busy) ? waitStatus(Busy, 0, packetEnd) : kIOReturnSuccess;
    if (!program(CS, idleCS)) return kIOReturnIOError;
    selected = false;
    return rc ? rc : limit(packetEnd);
}

IOReturn Pio::exchange(uint8_t tx, uint8_t *rx, uint64_t deadline) {
    if (!selected || !rx) return kIOReturnBadArgument;
    deadline = earlier(packetEnd, deadline);
    IOReturn rc = waitStatus(TxRoom, TxRoom, deadline);
    if (rc) return rc;
    if (lastStatus & RxReady) return kIOReturnOverrun;
    wr(DR, tx);
    rc = waitStatus(RxReady, RxReady, deadline);
    if (rc) return rc;
    *rx = static_cast<uint8_t>(rd(DR));
    return limit(deadline);
}

int Pio::selectCB(void *ctx, int active) {
    auto &p = *static_cast<Pio *>(ctx);
    IOReturn rc = p.setCS(active != 0);
    if (rc && !p.ioError) p.ioError = rc;
    return rc;
}
int Pio::exchangeCB(void *ctx, uint8_t tx, uint8_t *rx, uint64_t deadline) {
    auto &p = *static_cast<Pio *>(ctx);
    IOReturn rc = p.exchange(tx, rx, deadline);
    if (rc && !p.ioError) p.ioError = rc;
    return rc;
}
void Pio::delayCB(void *ctx, uint32_t us) {
    auto &p = *static_cast<Pio *>(ctx);
    const uint64_t until = earlier(p.end, nowUs() + us);
    while (p.permit.enabled()) {
        const uint64_t now = nowUs();
        if (now >= until) break;
        if (until - now >= 2000) IOSleep(1);
        else IODelay(static_cast<unsigned>(until - now));
    }
}
int Pio::identify(rx_fp_info &info, uint32_t &bootRetries) {
    stage = "ec-protocol";
    rx_fp_io io = {this, selectCB, exchangeCB, nowUs, delayCB};
    // An FPMCU emerging from its ACPI reset may reply before its EC host
    // command task is ready. Only repeat the HELLO framing/not-ready phase.
    for (;;) {
        int rc = rx_fp_identify(&io, &info);
        if (!rc) {
            ioError = limit(end);
            if (ioError) return ioError == kIOReturnTimeout ? RX_FP_TIME : RX_FP_IO;
        }
        if (rc != RX_FP_FRAME || info.stage != RX_FP_HELLO || selected || ioError ||
            limit(end) || bootRetries >= 30) return rc;
        ++bootRetries;
        delayCB(this, 25000);
    }
}

int Pio::readCapabilities(rx_fp_capabilities &caps) {
    rx_fp_io io = {this, selectCB, exchangeCB, nowUs, delayCB};
    return rx_fp_read_capabilities(&io, &caps);
}

IOReturn Pio::restore() {
    bool good = true;
    const bool present = targetPCI(pci);
    const uint16_t cmd = present ? pci->configRead16(kIOPCIConfigCommand) : UINT16_MAX;
    const bool accessible = regs && cmd != UINT16_MAX && (cmd & kIOPCICommandMemorySpace) &&
                            (rd(Caps) & SpiAndCS0Mask) == SpiAndCS0;
    if (configured && accessible) {
        // The cleanup budget is independent of an expired protocol deadline.
        // Only our bytes can occupy these FIFOs: prepare required both empty.
        const uint64_t until = nowUs() + CleanupUs;
        good = program(CS, idleCS);
        uint32_t s;
        do {
            s = rd(SR);
            if (s == UINT32_MAX) break;
            if (s & RxReady) (void)rd(DR);
            else if (!(s & Busy)) break;
            IODelay(1);
        } while (nowUs() < until);
        if (s == UINT32_MAX) good = false;
        else {
            if (!program(CR0, rd(CR0) & ~SSE)) good = false;
            s = rd(SR);
            if (s & Sticky) wr(SR, s & Sticky);
            const bool drained = !(rd(SR) & (Busy | RxReady | Sticky)) &&
                                 !(rd(TxFifo) & (0x3fu << 16));
            if (!drained) good = false;
            if (!program(CR1, oldCR1)) good = false;
            if (!program(Timeout, oldTO)) good = false;
            if (!clock(oldClock)) good = false;
            if (!program(CS, drained ? oldCS : idleCS)) good = false;
            if (!program(CR0, drained ? oldCR0 : oldCR0 & ~SSE)) good = false;
            if (!program(ClockGate, oldGate)) good = false;
        }
    } else if (configured) good = false;
    if (releasedReset && (!accessible || !program(Reset, oldReset, 3))) good = false;
    OSSafeReleaseNULL(map);
    regs = nullptr;
    if (addedDecode) {
        uint16_t c = present ? pci->configRead16(kIOPCIConfigCommand) : UINT16_MAX;
        if (c == UINT16_MAX) good = false;
        else {
            pci->configWrite16(kIOPCIConfigCommand, c & ~kIOPCICommandMemorySpace);
            if (pci->configRead16(kIOPCIConfigCommand) & kIOPCICommandMemorySpace) good = false;
        }
    }
    return good ? kIOReturnSuccess : kIOReturnIOError;
}

static IOPMPowerState powerStates[] = {
    {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {1, kIOPMDeviceUsable | kIOPMPowerOn, 0, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0}
};
} // namespace

class RedrixFingerprint : public IOService {
    OSDeclareDefaultStructors(RedrixFingerprint)
public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn setPowerState(unsigned long ordinal, IOService *device) override;
    IOReturn powerStateWillChangeTo(IOPMPowerFlags, unsigned long, IOService *device) override;
    IOReturn powerStateDidChangeTo(IOPMPowerFlags, unsigned long, IOService *device) override;
    IOReturn setProperties(OSObject *) override { return kIOReturnUnsupported; }
private:
    IOPCIDevice *pci = nullptr; // attached provider
    IOACPIPlatformDevice *child = nullptr;
    IOWorkLoop *loop = nullptr;
    IOTimerEventSource *timer = nullptr;
    IOLock *ioFence = nullptr;
    Permission permit;
    uint64_t powerDeadline = 0;
    UInt8 pmCap = 0;
    bool pciOpen = false, childOpen = false, pm = false, timerAdded = false, hasPSC = false;
    bool observing = false;
    bool powerReady();
    void releaseTarget();
    void tearDown();
    void detect();
    void publishInfo(const rx_fp_info &info);
    static void tick(OSObject *owner, IOTimerEventSource *);
    static IOReturn barrier(OSObject *, void *, void *, void *, void *) { return kIOReturnSuccess; }
};
OSDefineMetaClassAndStructors(RedrixFingerprint, IOService)

IOService *RedrixFingerprint::probe(IOService *provider, SInt32 *score) {
    IOACPIPlatformDevice *matched = copyChild(OSDynamicCast(IOPCIDevice, provider));
    if (!matched) return nullptr;
    matched->release();
    return IOService::probe(provider, score);
}

bool RedrixFingerprint::start(IOService *provider) {
    pci = OSDynamicCast(IOPCIDevice, provider);
    child = copyChild(pci);
    if (!child || !IOService::start(provider)) { OSSafeReleaseNULL(child); return false; }
    // Default PCI match category and normal exclusive opens, without seizing.
    pciOpen = pci->open(this);
    if (pciOpen) childOpen = child->open(this);
    if (!pciOpen || !childOpen) { tearDown(); return false; }
    ioFence = IOLockAlloc();
    loop = IOWorkLoop::workLoop();
    timer = IOTimerEventSource::timerEventSource(this, tick);
    if (!ioFence || !loop || !timer || loop->addEventSource(timer) != kIOReturnSuccess) {
        tearDown(); return false;
    }
    timerAdded = true;
    // Use system PM to reference CRFP's _PR0 and to bring up the PCI function.
    // Each power parent retains its own policy and any existing consumers.
    hasPSC = child->validateObject("_PSC") == kIOReturnSuccess;
    IOReturn rc = kIOReturnNoPower;
    if (pci->findPCICapability(1, &pmCap) && pmCap >= 0x40 && pmCap <= 0xf8 &&
        !(pmCap & 3) && pci->inPlane(gIOPowerPlane) && child->inPlane(gIOPowerPlane)) {
        PMinit();
        pm = true;
        // IOKit combines multiple parents' output flags. Fence each parent
        // independently before it can power down during an active transaction.
        pci->registerInterestedDriver(this);
        child->registerInterestedDriver(this);
        observing = true;
        rc = pci->addPowerChild(this);
        if (!rc) rc = child->addPowerChild(this);
        if (!rc) rc = registerPowerDriver(this, powerStates, 2);
        if (!rc) rc = changePowerStateTo(1);
    }
    setProperty("HardwareStage", "system-power");
    setProperty("ProbeStatus", rc ? "power-unavailable" : "waiting-for-power");
    powerDeadline = nowUs() + PowerWaitUs;
    if (!rc) rc = timer->setTimeoutMS(1);
    if (rc) {
        setProperty("DriverError", static_cast<uint32_t>(rc), 32);
        setProperty("ProbeStatus", "power-unavailable");
        releaseTarget();
    }
    registerService();
    return true;
}

IOReturn RedrixFingerprint::setPowerState(unsigned long ordinal, IOService *device) {
    if (device == this) {
        __atomic_store_n(&permit.power, ordinal == 1 ? 1u : 0u, __ATOMIC_RELEASE);
        // Acknowledge sleep only after the active transfer has deasserted CS,
        // restored its register snapshot and dropped its BAR mapping.
        if (ordinal == 0 && ioFence) { IOLockLock(ioFence); IOLockUnlock(ioFence); }
    }
    return kIOPMAckImplied;
}

IOReturn RedrixFingerprint::powerStateWillChangeTo(IOPMPowerFlags, unsigned long, IOService *dev) {
    unsigned bit = dev == pci ? 1u : dev == child ? 2u : 0u;
    if (bit) {
        __atomic_fetch_or(&permit.parentTransitions, bit, __ATOMIC_RELEASE);
        IOLockLock(ioFence);
        IOLockUnlock(ioFence);
    }
    return kIOPMAckImplied;
}
IOReturn RedrixFingerprint::powerStateDidChangeTo(IOPMPowerFlags, unsigned long, IOService *dev) {
    unsigned bit = dev == pci ? 1u : dev == child ? 2u : 0u;
    if (bit) __atomic_fetch_and(&permit.parentTransitions, ~bit, __ATOMIC_RELEASE);
    return kIOPMAckImplied;
}

bool RedrixFingerprint::powerReady() {
    if (!permit.enabled() || getPowerState() != 1 || !targetPCI(pci)) return false;
    // addPowerChild can report success on allocation failure. Verify each link
    // in the power plane before relying on the corresponding domain request.
    OSIterator *parents = getParentIterator(gIOPowerPlane);
    if (!parents) return false;
    bool hasPCI = false, hasChild = false;
    while (OSObject *obj = parents->getNextObject()) {
        auto link = OSDynamicCast(IORegistryEntry, obj);
        if (!link) continue;
        hasPCI |= pci->isChild(link, gIOPowerPlane);
        hasChild |= child->isChild(link, gIOPowerPlane);
    }
    bool joined = parents->isValid() && hasPCI && hasChild;
    parents->release();
    if (!joined) return false;
    unsigned long on = child->maxCapabilityForDomainState(kIOPMPowerOn);
    if (!on || child->getPowerState() != on) return false;
    uint16_t csr = pci->configRead16(pmCap + 4);
    if (csr == UINT16_MAX || (csr & 3)) return false;
    UInt64 dstate = 0;
    return !hasPSC || (child->evaluateInteger("_PSC", &dstate) == kIOReturnSuccess && !dstate);
}

void RedrixFingerprint::publishInfo(const rx_fp_info &i) {
    setProperty("ECHostProtocolVersion", 3, 8);
    setProperty("FPInfoVersion", i.info_version, 8);
    setProperty("SensorVendor", i.vendor, 32);      setProperty("SensorProduct", i.product, 32);
    setProperty("SensorModel", i.model, 32);        setProperty("SensorVersion", i.version, 32);
    setProperty("Width", i.width, 16);              setProperty("Height", i.height, 16);
    setProperty("BitsPerPixel", i.bpp, 16);         setProperty("PixelFormat", i.pixel_format, 32);
    setProperty("FrameBytes", i.frame_bytes, 32);   setProperty("SensorErrors", i.errors, 16);
    if (i.info_version >= 2) {
        setProperty("CaptureTypeCount", i.capture_types, 16);
        setProperty("VendorImageOffset", i.image_offset, 32);
    }
    if (i.info_version >= 1) {
        setProperty("TemplateBytes", i.template_bytes, 32);
        setProperty("TemplateVersion", i.template_version, 32);
        setProperty("MaxTemplates", i.template_max, 16);
    }
}

void RedrixFingerprint::detect() {
    if (!pciOpen || !childOpen || __atomic_load_n(&permit.stopping, __ATOMIC_ACQUIRE)) return;
    IOLockLock(ioFence);
    const bool ready = nowUs() < powerDeadline && powerReady();
    const uint64_t afterPM = nowUs();
    if (!ready || afterPM >= powerDeadline) {
        IOLockUnlock(ioFence);
        IOReturn rc = kIOReturnTimeout;
        if (afterPM < powerDeadline) {
            rc = timer->setTimeoutMS(5);
            if (!rc) return;
        }
        setProperty("DriverError", static_cast<uint32_t>(rc), 32);
        setProperty("ProbeStatus", "power-unavailable");
        releaseTarget();
        return;
    }
    Pio spi(pci, permit, afterPM + DetectionUs);
    rx_fp_info info = {};
    uint32_t bootRetries = 0;
    int protocol = RX_FP_OK;
    IOReturn status = spi.prepare();
    const bool attempted = status == kIOReturnSuccess;
    if (attempted) protocol = spi.identify(info, bootRetries);
    if (!status) status = spi.ioError;
    // Keep the verified identity independent from the optional read-only capability queries.
    rx_fp_capabilities caps = {};
    const bool identified = attempted && !status && protocol == RX_FP_OK;
    int capError = identified ? spi.readCapabilities(caps) : RX_FP_ARGUMENT;
    IOReturn capIOError = identified ? spi.ioError : kIOReturnSuccess;
    IOReturn cleanup = spi.restore();
    IOLockUnlock(ioFence);
    // Close both nubs and relinquish the two PM connections before reporting completion.
    releaseTarget();
    setProperty("HardwareStage", spi.stage);
    setProperty("DriverError", static_cast<uint32_t>(status), 32);
    setProperty("CleanupError", static_cast<uint32_t>(cleanup), 32);
    setProperty("SSPStatus", spi.lastStatus, 32);
    if (spi.referenceHz) setProperty("SSPReferenceHz", spi.referenceHz, 32);
    if (attempted) {
        setProperty("SPIClockHz", TargetHz, 32);
        setProperty("ProtocolError", static_cast<uint32_t>(protocol), 32);
        setProperty("ProtocolStage", info.stage, 32);
        setProperty("ECResult", info.ec_result, 16);
        setProperty("ProtocolRetries", info.retries, 32);
        setProperty("BootRetries", bootRetries, 32);
        if (info.mask_known) setProperty("FPInfoVersionMask", info.version_mask, 32);
        if (identified) {
            publishInfo(info);
            if (caps.have_mode_versions) setProperty("FPModeVersionMask", caps.mode_versions, 32);
            if (caps.have_event_versions) setProperty("EventVersionMask", caps.event_versions, 32);
            if (caps.have_observed_mode) setProperty("ObservedFPMode", caps.observed_mode, 32);
            setProperty("CapabilityError", static_cast<uint32_t>(capError), 32);
            setProperty("CapabilityIOError", static_cast<uint32_t>(capIOError), 32);
            setProperty("CapabilityECResult", caps.last_ec_result, 16);
        }
    }
    const char *result = cleanup ? "restore-failed" : status ? "controller-error" :
                         protocol != RX_FP_OK ? "identification-failed" : "identified";
    setProperty("ProbeStatus", result);
}
void RedrixFingerprint::tick(OSObject *owner, IOTimerEventSource *) {
    static_cast<RedrixFingerprint *>(owner)->detect();
}
void RedrixFingerprint::releaseTarget() {
    if (observing) {
        child->deRegisterInterestedDriver(this);
        pci->deRegisterInterestedDriver(this);
        observing = false;
    }
    if (pm) { PMstop(); pm = false; }
    if (childOpen) { child->close(this); childOpen = false; }
    if (pciOpen) { pci->close(this); pciOpen = false; }
    OSSafeReleaseNULL(child);
}
void RedrixFingerprint::tearDown() {
    __atomic_store_n(&permit.stopping, 1u, __ATOMIC_RELEASE);
    if (timerAdded) {
        timer->disable();
        timer->cancelTimeout();
        loop->removeEventSource(timer);
        loop->runAction(barrier, this);
        timerAdded = false;
    }
    releaseTarget();
    OSSafeReleaseNULL(timer);
    OSSafeReleaseNULL(loop);
    if (ioFence) { IOLockFree(ioFence); ioFence = nullptr; }
}
void RedrixFingerprint::stop(IOService *provider) {
    tearDown();
    IOService::stop(provider);
}
