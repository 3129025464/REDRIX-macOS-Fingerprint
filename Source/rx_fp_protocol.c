/* SPDX-License-Identifier: BSD-3-Clause
 * ChromiumOS EC host protocol v3. REDRIX reads identity and command capabilities.
 * The firmware's public wire layouts are documented in PROTOCOL.md.
 */
#include "rx_fp_protocol.h"

enum { HEADER=8, MAX_CAPTURES=10, PREFIX=36, MAX_BODY=PREFIX+20*MAX_CAPTURES,
       WINDOW_US=200000, RECOVERY_US=200, ATTEMPTS=4 };
enum { CMD_HELLO=0x0001, CMD_VERSIONS=0x0008, CMD_EVENT=0x0067, CMD_MODE=0x0402,
       CMD_INFO=0x0403, EC_UNKNOWN_CMD=1, EC_BAD_VERSION=6, EC_BUSY=16 };
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return le16(p) | (uint32_t)le16(p+2) << 16; }
static uint8_t sum(const uint8_t *p,size_t n) {
    uint8_t v=0;
    for (size_t i=0; i<n; i++) v=(uint8_t)(v+p[i]);
    return v;
}
struct reply {
    uint8_t payload[MAX_BODY];
    size_t size;
    uint16_t ec;
};
static int valid_io(const struct rx_fp_io *io) {
    return io && io->select && io->exchange && io->now_us && io->delay_us;
}
static int transfer(const struct rx_fp_io *io,uint8_t tx,uint8_t *rx,uint64_t until) {
    if (io->now_us(io->context)>=until) return RX_FP_TIME;
    if (io->exchange(io->context,tx,rx,until))
        return io->now_us(io->context)>=until ? RX_FP_TIME : RX_FP_IO;
    return RX_FP_OK;
}
static int transaction(const struct rx_fp_io *io,const uint8_t *request,size_t request_len,
                       struct reply *r) {
    uint8_t b, header[HEADER];
    const uint64_t until=io->now_us(io->context)+WINDOW_US;
    for (size_t n=0; n<request_len; ++n) {
        int rc=transfer(io,request[n],&b,until);
        if (rc) return rc;
        if (b==0xfc || b==0xfb || b==0xed) return RX_FP_FRAME;
    }
    for (;;) {
        int rc=transfer(io,0xff,&b,until);
        if (rc) return rc;
        if (b==0xec) break;
        if (b!=0xfd && b!=0xf8 && b!=0xf9 && b!=0xfa) return RX_FP_FRAME;
    }
    for (unsigned n=0; n<HEADER; ++n) {
        int rc=transfer(io,0xff,header+n,until);
        if (rc) return rc;
    }
    if (header[0]!=3 || le16(header+6)!=0) return RX_FP_HEADER;
    const size_t length=le16(header+4);
    if (length>sizeof(r->payload)) return RX_FP_SIZE;
    for (size_t n=0;n<length;++n) {
        int rc=transfer(io,0xff,r->payload+n,until);
        if (rc) return rc;
    }
    if ((uint8_t)(sum(header,sizeof(header))+sum(r->payload,length))!=0) return RX_FP_CHECKSUM;
    r->size=length;
    r->ec=le16(header+2);
    return r->ec ? RX_FP_EC : RX_FP_OK;
}
static int query(const struct rx_fp_io *io,uint16_t cmd,uint8_t version,const uint8_t *data,
                 uint8_t length,struct reply *r,uint32_t *retries) {
    uint8_t req[HEADER+4]={3,0,(uint8_t)cmd,(uint8_t)(cmd>>8),version,0,length,0};
    if (length>4 || (length && !data)) return RX_FP_ARGUMENT;
    for (unsigned n=0;n<length;++n) req[HEADER+n]=data[n];
    req[1]=(uint8_t)(0-sum(req,HEADER+length));
    for (int i=0;i<ATTEMPTS;++i) {
        r->ec=UINT16_MAX;
        r->size=0;
        io->delay_us(io->context,RECOVERY_US);
        if (io->select(io->context,1)) { (void)io->select(io->context,0); return RX_FP_IO; }
        int rc=transaction(io,req,HEADER+length,r);
        if (io->select(io->context,0)) return RX_FP_IO;
        if ((rc!=RX_FP_FRAME && !(rc==RX_FP_EC && r->ec==EC_BUSY)) || i+1==ATTEMPTS) return rc;
        ++*retries;
        io->delay_us(io->context,1000);
    }
    return RX_FP_IO;
}
static int versions(const struct rx_fp_io *io, uint16_t cmd, struct reply *r,
                    uint32_t *mask, uint32_t *retries) {
    const uint8_t arg[2]={(uint8_t)cmd,(uint8_t)(cmd>>8)};
    int rc=query(io,CMD_VERSIONS,1,arg,sizeof(arg),r,retries);
    if (rc) return rc;
    if (r->size!=4) return RX_FP_SIZE;
    *mask=le32(r->payload);
    return RX_FP_OK;
}
static int legacy_lookup(int rc, const struct reply *r) {
    return rc==RX_FP_EC && (r->ec==EC_UNKNOWN_CMD || r->ec==EC_BAD_VERSION);
}
static int parse_info(const struct reply *reply, uint8_t version, struct rx_fp_info *info) {
    const uint8_t *p=reply->payload;
    const size_t size=reply->size;
    if (version<2) {
        if (size!=(version==1 ? 48u : 32u)) return RX_FP_SIZE;
        info->frame_bytes=le32(p+16); info->pixel_format=le32(p+20);
        info->width=le16(p+24); info->height=le16(p+26); info->bpp=le16(p+28); info->errors=le16(p+30);
        if (version==1) {
            info->template_bytes=le32(p+32); info->template_max=le16(p+36); info->template_version=le32(p+44);
        }
    } else {
        const size_t stride=version==3 ? 20u : 16u;
        if (size<PREFIX || (size-PREFIX)%stride) return RX_FP_SIZE;
        const size_t slots=(size-PREFIX)/stride;
        const uint16_t count=le16(p+16);
        if (!count || count>slots || slots>MAX_CAPTURES) return RX_FP_SIZE;
        const uint8_t *vendor_frame=0;
        for (unsigned i=0; i<count; ++i) {
            const uint8_t *frame=p+PREFIX+i*stride;
            if (frame[stride-1] || (version==3 && le32(frame+4)>le32(frame))) return RX_FP_LAYOUT;
            if (frame[stride-2]==0) {
                if (vendor_frame) return RX_FP_LAYOUT;
                vendor_frame=frame;
            }
        }
        if (!vendor_frame) return RX_FP_LAYOUT;
        info->capture_types=count;
        info->frame_bytes=le32(vendor_frame);
        info->image_offset=version==3 ? le32(vendor_frame+4) : 0;
        const uint8_t *format=vendor_frame+(version==3 ? 8u : 4u);
        info->pixel_format=le32(format); info->width=le16(format+4); info->height=le16(format+6); info->bpp=le16(format+8);
        info->errors=le16(p+18); info->template_bytes=le32(p+20); info->template_max=le16(p+24); info->template_version=le32(p+32);
    }
    info->vendor=le32(p); info->product=le32(p+4); info->model=le32(p+8); info->version=le32(p+12);
    info->info_version=version;
    return RX_FP_OK;
}
int rx_fp_identify(const struct rx_fp_io *io,struct rx_fp_info *info) {
    if (!info || !valid_io(io)) return RX_FP_ARGUMENT;
    *info=(struct rx_fp_info){0};
    struct reply r;
    const uint8_t nonce[]={0x78,0x56,0x34,0x12};
    info->stage=RX_FP_HELLO;
    int rc=query(io,CMD_HELLO,0,nonce,sizeof(nonce),&r,&info->retries);
    info->ec_result=r.ec;
    if (rc) return rc;
    if (r.size!=4) return RX_FP_SIZE;
    if (le32(r.payload)!=0x1336597c) return RX_FP_ECHO;
    info->stage=RX_FP_VERSIONS;
    rc=versions(io,CMD_INFO,&r,&info->version_mask,&info->retries);
    info->ec_result=r.ec;
    uint8_t version=1;
    if (!rc) {
        info->mask_known=1;
        if (!(info->version_mask & 15u)) return RX_FP_VERSION;
        for (version=3; !(info->version_mask & (1u<<version)); --version) {}
    } else if (!legacy_lookup(rc,&r)) return rc;
    info->stage=RX_FP_INFO;
    rc=query(io,CMD_INFO,version,0,0,&r,&info->retries);
    if (!info->mask_known && rc==RX_FP_EC && r.ec==EC_BAD_VERSION) {
        version=0;
        rc=query(io,CMD_INFO,0,0,0,&r,&info->retries);
    }
    info->ec_result=r.ec;
    if (rc) return rc;
    rc=parse_info(&r,version,info);
    if (!rc) info->stage=RX_FP_COMPLETE;
    return rc;
}
int rx_fp_read_capabilities(const struct rx_fp_io *io,struct rx_fp_capabilities *caps) {
    if (!caps || !valid_io(io)) return RX_FP_ARGUMENT;
    *caps=(struct rx_fp_capabilities){0};
    struct reply r;
    int rc=versions(io,CMD_MODE,&r,&caps->mode_versions,&caps->retries);
    caps->last_ec_result=r.ec;
    if (rc && !legacy_lookup(rc,&r)) return rc;
    caps->have_mode_versions=!rc;
    rc=versions(io,CMD_EVENT,&r,&caps->event_versions,&caps->retries);
    caps->last_ec_result=r.ec;
    if (rc && !legacy_lookup(rc,&r)) return rc;
    caps->have_event_versions=!rc;
    if (caps->have_mode_versions && (caps->mode_versions&1)) {
        const uint8_t read_mode[4]={0,0,0,0x80};  /* FP_MODE_DONT_CHANGE */
        rc=query(io,CMD_MODE,0,read_mode,sizeof(read_mode),&r,&caps->retries);
        caps->last_ec_result=r.ec;
        if (rc) return rc;
        if (r.size!=4) return RX_FP_SIZE;
        caps->observed_mode=le32(r.payload);
        caps->have_observed_mode=1;
    }
    return RX_FP_OK;
}
/* ACPI NameSeg padding underscores may be present in a namespace provider's
 * spelling or in coreboot's ASL resource. Compare complete, rooted segments. */
static int equal_namepath(const uint8_t *p,size_t n,const char *expected) {
    if (!n || p[0]!='\\' || *expected++!='\\') return 0;
    ++p; --n;
    while (n) {
        uint8_t a[4]={'_','_','_','_'}, b[4]={'_','_','_','_'};
        unsigned i=0,j=0;
        while (n && *p!='.' && *p) { if (i==4) return 0; a[i++]=*p++; --n; }
        while (*expected && *expected!='.') { if (j==4) return 0; b[j++]=(uint8_t)*expected++; }
        if (!i || !j) return 0;
        for (i=0;i<4;i++) if (a[i]!=b[i]) return 0;
        if (n==1 && *p==0) return *expected==0;
        if (!n || *p++!='.' || *expected++!='.') return 0;
        --n;
    }
    return 0;
}
int rx_fp_crs(const uint8_t *p,size_t left,const char *parent,uint32_t *hz) {
    if (!p || !hz || !parent) return RX_FP_ARGUMENT;
    *hz=0;
    uint32_t speed=0;
    while (left) {
        size_t head=(*p&0x80)?3:1;
        if (left<head) break;
        size_t count=head==3 ? le16(p+1) : (*p&7u);
        if (count>left-head) break;
        size_t size=head+count;
        if (*p==0x79) {
            if (size!=2 || size!=left || !speed) break;
            *hz=speed; return RX_FP_OK;
        }
        if (*p==0x8e) {
            if (speed || size<22 || (p[3]!=1 && p[3]!=2) || p[4]!=0 || p[5]!=2 ||
                !(p[6]&2) || (p[6]&1) || le16(p+7)!=0 || p[9]!=1) break;
            size_t typed=le16(p+10);
            if (typed<9 || typed>=size-12) break;
            if (p[16]!=8 || p[17]!=0 || p[18]!=0 || le16(p+19)!=0 || le32(p+12)!=1000000) break;
            if (!equal_namepath(p+12+typed,size-12-typed,parent)) break;
            speed=le32(p+12);
        }
        p+=size; left-=size;
    }
    return RX_FP_CRS;
}
