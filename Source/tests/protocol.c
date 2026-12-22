/* SPDX-License-Identifier: BSD-3-Clause */
#include "../rx_fp_protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum scenario {
    NORMAL, V0, V1, V2, V3_COMPACT, LEGACY_1, LEGACY_0, OTHER_MASK, ZERO_MASK, ADVERTISED_REJECT,
    BUSY, TRANSIENT, TIMEOUT, BAD_SUM, BAD_HEADER, LONG_REPLY, BAD_ECHO, IO_FAIL, NO_SENSOR,
    BUSY_ALWAYS, SHORT_BODY, RELEASE_FAIL, BAD_MASK_LEN, MASK_DENIED, TRUNCATED,
    DUPLICATE_VENDOR, NO_VENDOR, BAD_OFFSET, BAD_PAD, NO_TYPES, TOO_MANY, V1_SHORT
};
enum cap_case { CAPS_ALL, CAPS_MASKS_ONLY, CAPS_QUERY_ABSENT, CAPS_MALFORMED, CAPS_MODE_FAIL,
                CAPS_NO_EVENTS, CAPS_SHORT_MODE };
struct wire {
    enum scenario mode;
    enum cap_case cap_case;
    uint64_t us;
    unsigned requests, len, offset, ready, command, got_version, mode_reads, mode_queries, event_queries;
    int active;
    uint8_t request[12], response[260];
};
static void u16(uint8_t *p,unsigned v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static void u32(uint8_t *p,unsigned v) { u16(p,v); u16(p+2,v>>16); }
static unsigned read16(const uint8_t *p) { return p[0]+((unsigned)p[1]<<8); }
static uint64_t clock_us(void *s) { return ((struct wire *)s)->us; }
static void delay(void *s,uint32_t us) { ((struct wire *)s)->us+=us; }
static int select_bus(void *s,int on) {
    struct wire *w=s;
    assert(!!on!=!!w->active);
    w->active=on;
    if (on) { w->len=0; w->offset=0; w->ready=0; ++w->requests; }
    return !on && w->mode==RELEASE_FAIL;
}
static unsigned info_reply(struct wire *w, uint8_t *p, unsigned v) {
    u32(p,0x12345678); u32(p+4,0x99); u32(p+8,0x233);u32(p+12,0x44);
    if (v<2) {
        u32(p+16,16384); u32(p+20,0x20203959); u16(p+24,128);u16(p+26,128);u16(p+28,8);
        if (v) { u32(p+32,1337);u16(p+36,5);u32(p+44,4); }
        return w->mode==V1_SHORT ? 47 : (v?48:32);
    }
    unsigned stride=(v==3?20:16);
    u16(p+16,w->mode==NO_TYPES ? 0 : w->mode==TOO_MANY ? 11 : 2);
    u16(p+18,3);u32(p+20,1337);u16(p+24,5);u32(p+32,4);
    for (unsigned i=0;i<2;++i) {
        uint8_t *f=p+36+i*stride;
        u32(f,16416+i);
        if (v==3) u32(f+4,w->mode==BAD_OFFSET ? 20000 : 32);
        uint8_t *fmt=f+(v==3?8:4);
        u32(fmt,0x20203959);u16(fmt+4,100+i);u16(fmt+6,130+i);u16(fmt+8,8);
        f[stride-2]=(uint8_t)(i==0 ? (w->mode==DUPLICATE_VENDOR?0:4) : (w->mode==NO_VENDOR?3:0));
        if (w->mode==BAD_PAD) f[stride-1]=1;
    }
    if (w->mode==TRUNCATED) return 36+stride;
    return 36+stride*(w->mode==V3_COMPACT || v==2?2:10);
}
static unsigned versions_reply(struct wire *w, unsigned target, uint8_t *p, unsigned *ec) {
    unsigned mask=0;
    if (target==0x403) {
        if (w->mode==LEGACY_1 || w->mode==LEGACY_0) *ec=1;
        else if (w->mode==MASK_DENIED) *ec=4;
        else if (w->mode==OTHER_MASK) mask=1u<<7;
        else if (w->mode==ZERO_MASK) mask=0;
        else if (w->mode==V0) mask=1;
        else if (w->mode==V1 || w->mode==V1_SHORT) mask=2;
        else if (w->mode==V2) mask=4;
        else mask=15;
        if (w->mode==BAD_MASK_LEN) return 3;
    } else if (target==0x402 || target==0x67) {
        if (target==0x402) {++w->mode_queries;mask=(w->cap_case==CAPS_MASKS_ONLY?2:3);}
        else {++w->event_queries;mask=w->cap_case==CAPS_NO_EVENTS?0:11;}
        if (w->cap_case==CAPS_QUERY_ABSENT) *ec=6;
        if (w->cap_case==CAPS_MALFORMED && target==0x67) return 2;
    } else assert(0);
    u32(p,mask);
    return *ec?0:4;
}
static void encode(struct wire *w) {
    const unsigned ver=w->request[4]; unsigned n=0,ec=0;
    w->command=read16(w->request+2);
    uint8_t *p=w->response;memset(p,0,sizeof(w->response));p[0]=3;
    assert(w->request[0]==3 && w->request[5]==0 && w->request[7]==0);
    uint8_t ck=0;for (unsigned i=0;i<w->len;i++) ck+=w->request[i];assert(ck==0);
    if (w->command==1) {
        assert(ver==0 && w->len==12 && !memcmp(w->request+8,"\170\126\064\022",4));
        n=4;u32(p+8,w->mode==BAD_ECHO?0:0x1336597c);
    } else if (w->command==8) {
        assert(ver==1 && w->len==10);n=versions_reply(w,read16(w->request+8),p+8,&ec);
    } else if (w->command==0x403) {
        assert(ver<=3 && w->len==8);w->got_version=ver;
        if ((w->mode==LEGACY_0 && ver==1) || w->mode==ADVERTISED_REJECT) ec=6;
        else if ((w->mode==BUSY && w->requests==3) || w->mode==BUSY_ALWAYS) ec=16;
        else if (w->mode==NO_SENSOR) ec=1;
        else n=info_reply(w,p+8,ver);
    } else {
        assert(w->command==0x402 && ver==0 && w->len==12);
        assert(!memcmp(w->request+8,"\0\0\0\200",4)); /* read-only mode */
        ++w->mode_reads;
        if (w->cap_case==CAPS_MODE_FAIL) ec=4;
        else {n=w->cap_case==CAPS_SHORT_MODE?3:4;u32(p+8,0x00000020);}
    }
    if (w->mode==LONG_REPLY) n=237;
    if (w->mode==SHORT_BODY) n=2;
    if (w->mode==BAD_HEADER) p[7]=1;
    u16(p+2,ec);u16(p+4,n);ck=0;for(unsigned i=0;i<n+8;++i) ck+=p[i];
    p[1]=(uint8_t)(-ck+(w->mode==BAD_SUM));
}
static int exchange(void *s,uint8_t tx,uint8_t *rx,uint64_t until) {
    struct wire *w=s; assert(w->active && w->us<until); w->us+=10;
    if (w->mode==IO_FAIL) return -1;
    if (!w->ready) {
        assert(w->len<sizeof(w->request)); w->request[w->len++]=tx; *rx=0xf9;
        if (w->len>=8 && w->len==8u+w->request[6]) {w->ready=1;encode(w);} return 0;
    }
    assert(tx==0xff);
    if (w->mode==TRANSIENT && w->requests==1) { *rx=0xfc; return 0; }
    if (w->mode==TIMEOUT || w->offset<33) *rx=0xfa;
    else if (w->offset==33) *rx=0xec;
    else {assert(w->offset-34<sizeof(w->response)); *rx=w->response[w->offset-34];}
    ++w->offset; return 0;
}
static void resources(void) {
    uint8_t buf[96]={0x8e,0,0,1,0,2,2,0,0,1,9,0,0x40,0x42,0x0f,0,8,0,0,0,0};
    const char *path="\\_SB_.PCI0.SPI1"; const char *parent="\\_SB.PCI0.SPI1";
    size_t len=21+strlen(path)+1;memcpy(buf+21,path,strlen(path)+1);u16(buf+1,(unsigned)(len-3));
    buf[len]=0x79;uint32_t hz=0;assert(!rx_fp_crs(buf,len+2,parent,&hz) && hz==1000000);
    for (size_t n=0;n<len+2;n++) assert(rx_fp_crs(buf,n,parent,&hz));
    assert(rx_fp_crs(buf,len+2,"\\_SB.PCI0.SPI0",&hz));
    const unsigned fields[]={5,6,7,9,10,12,16,17,18,19};
    for(unsigned i=0;i<sizeof(fields)/sizeof(*fields);i++){unsigned k=fields[i];buf[k]^=1;assert(rx_fp_crs(buf,len+2,parent,&hz));buf[k]^=1;}
    memcpy(buf+len,buf,len);buf[2*len]=0x79;buf[2*len+1]=0;assert(rx_fp_crs(buf,2*len+2,parent,&hz));
}
static void identity(enum scenario mode,int expected,unsigned count,int version) {
    struct wire w={.mode=mode};struct rx_fp_io io={&w,select_bus,exchange,clock_us,delay};struct rx_fp_info d;
    int actual=rx_fp_identify(&io,&d);
    if (actual!=expected || w.requests!=count) fprintf(stderr,"scenario %d: result=%d requests=%u\n",mode,actual,w.requests);
    assert(actual==expected && !w.active && w.requests==count);
    if (!expected) {
        assert(d.stage==RX_FP_COMPLETE && d.vendor==0x12345678 && d.product==0x99 && d.info_version==version);
        assert(d.width==(version>=2?101:128) && d.height==(version>=2?131:128) && d.bpp==8);
        assert(d.capture_types==(version>=2?2:0) && d.image_offset==(version==3?32u:0u));
        assert(d.template_max==(version?5:0) && d.template_version==(version?4:0));
        assert(d.mask_known==(mode!=LEGACY_0 && mode!=LEGACY_1));
    }
    if (mode==TIMEOUT) assert(w.us<201000);
    if (mode==BUSY || mode==TRANSIENT) assert(d.retries==1);
}
static void capabilities(enum cap_case mode,int expected,unsigned count) {
    struct wire w={.cap_case=mode};struct rx_fp_io io={&w,select_bus,exchange,clock_us,delay};struct rx_fp_capabilities c;
    assert(rx_fp_read_capabilities(&io,&c)==expected && w.requests==count && !w.active);
    assert(w.mode_queries==1 && w.event_queries==1);
    assert(c.have_mode_versions==(mode!=CAPS_QUERY_ABSENT));
    assert(c.have_event_versions==(mode!=CAPS_QUERY_ABSENT && mode!=CAPS_MALFORMED));
    assert(c.have_observed_mode==(mode==CAPS_ALL || mode==CAPS_NO_EVENTS));
    if (c.have_observed_mode) assert(w.mode_reads==1 && c.observed_mode==0x20);
    if (c.have_event_versions) assert(c.event_versions==(mode==CAPS_NO_EVENTS?0u:11u));
}
int main(void) {
    identity(NORMAL,0,3,3);identity(V0,0,3,0);identity(V1,0,3,1);identity(V2,0,3,2);identity(V3_COMPACT,0,3,3);
    identity(LEGACY_1,0,3,1);identity(LEGACY_0,0,4,0);identity(OTHER_MASK,RX_FP_VERSION,2,0);identity(ZERO_MASK,RX_FP_VERSION,2,0);
    identity(ADVERTISED_REJECT,RX_FP_EC,3,0);identity(BUSY,0,4,3);identity(TRANSIENT,0,4,3);identity(TIMEOUT,RX_FP_TIME,1,0);
    identity(BAD_SUM,RX_FP_CHECKSUM,1,0);identity(BAD_HEADER,RX_FP_HEADER,1,0);identity(LONG_REPLY,RX_FP_SIZE,1,0);
    identity(BAD_ECHO,RX_FP_ECHO,1,0);identity(IO_FAIL,RX_FP_IO,1,0);identity(NO_SENSOR,RX_FP_EC,3,0);identity(BUSY_ALWAYS,RX_FP_EC,6,0);
    identity(SHORT_BODY,RX_FP_SIZE,1,0);identity(RELEASE_FAIL,RX_FP_IO,1,0);identity(BAD_MASK_LEN,RX_FP_SIZE,2,0);identity(MASK_DENIED,RX_FP_EC,2,0);
    identity(TRUNCATED,RX_FP_SIZE,3,0);identity(DUPLICATE_VENDOR,RX_FP_LAYOUT,3,0);identity(NO_VENDOR,RX_FP_LAYOUT,3,0);
    identity(BAD_OFFSET,RX_FP_LAYOUT,3,0);identity(BAD_PAD,RX_FP_LAYOUT,3,0);identity(NO_TYPES,RX_FP_SIZE,3,0);identity(TOO_MANY,RX_FP_SIZE,3,0);
    identity(V1_SHORT,RX_FP_SIZE,3,0);
    capabilities(CAPS_ALL,0,3);capabilities(CAPS_MASKS_ONLY,0,2);capabilities(CAPS_QUERY_ABSENT,0,2);
    capabilities(CAPS_MALFORMED,RX_FP_SIZE,2);capabilities(CAPS_MODE_FAIL,RX_FP_EC,3);capabilities(CAPS_NO_EVENTS,0,3);capabilities(CAPS_SHORT_MODE,RX_FP_SIZE,3);
    resources();
    puts("PASS 32 identity and 7 read-only capability wire scenarios; ACPI parent, mode, CS0, clock, duplicates and truncation");
}
