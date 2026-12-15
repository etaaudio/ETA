/* etad sender with a group of two receivers (revision 1.9, SPEC 11.4): late joiner base, interleaving, leave and rejoin. */
#include "etad.h"
#include "eta_timeline.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RATE 48000
#define RF 12000
#define T0 1000000000ull
#define CYC 500000ull
static eta_shm *shm; static eta_lap lap, nxt; static uint64_t wpos;
static void wr(uint64_t upto){for(;wpos<upto;wpos++){int16_t l=(int16_t)(wpos*7u+3u),r=(int16_t)~(wpos*13u);uint8_t*p=shm->ring+(wpos%RF)*4;memcpy(p,&l,2);memcpy(p+2,&r,2);}atomic_store(&shm->write_pos,wpos);}
static void ptick(uint64_t now){while(now>=nxt.host){lap=nxt;eta_lap_next(&nxt,0);eta_anchor_publish(&shm->anchor,&lap,0);}}
static int64_t tgt(uint64_t now){eta_anchor_val a=eta_anchor_read(&shm->anchor);return eta_target_pos(&a,now,RATE,&shm->timebase);}
static struct { uint64_t next_pos, frames; uint32_t next_seq, first; bool have; int fails; uint64_t start; int64_t first_mac; } rx[2];
static int order_first[2];
static int last_member=-1, cyc_first=-1;
static void check(int i, const void *buf, size_t len){
    eta_audio_hdr h; assert(!eta_audio_hdr_read(buf,len,&h));
    if(h.flags&ETA_F_CYCLE_START){ if(cyc_first<0){cyc_first=i;} }
    if(rx[i].have){ if(h.seq!=rx[i].next_seq) rx[i].fails++; if(h.pos!=rx[i].next_pos) rx[i].fails++; }
    else { rx[i].first=h.seq; rx[i].start=h.pos; rx[i].first_mac=-1; }
    rx[i].have=true; rx[i].next_seq=h.seq+1; rx[i].next_pos=h.pos+h.frames; rx[i].frames+=h.frames;
    /* sample check: mac pos = stream_base + base_i + pos */
    uint64_t base=atomic_load(&shm->stream_base)+atomic_load(&W.base[i]);
    const uint8_t*s=(const uint8_t*)buf+ETA_AUDIO_HDR;
    for(uint32_t k=0;k<h.frames;k++){int32_t l;memcpy(&l,s+k*8,4);uint64_t mac=base+h.pos+k;
        if(l!=(int32_t)((uint32_t)(uint16_t)(int16_t)(mac*7u+3u)<<16)) rx[i].fails++;}
    last_member=i;
}
static int s0(const uint8_t d[6], const void *b, size_t n){(void)d;check(0,b,n);return 0;}
static int s1(int ifi,const uint8_t d[6], const void *b, size_t n){(void)d;assert(ifi==3);check(1,b,n);return 0;}
static void run(uint64_t a,uint64_t b){for(uint64_t i=a;i<b;i++){uint64_t now=T0+i*CYC;ptick(now);wr((uint64_t)(tgt(now)+480));cyc_first=-1;sender_cycle(now);if(cyc_first>=0)order_first[cyc_first]++;}}
int main(void){
    shm=calloc(1,sizeof*shm); shm->ring_bytes=ETA_SHM_RING_BYTES; W.shm=shm;
    shm->phys=ETA_SHM_PHYS_S16; shm->rate=RATE; shm->bytes_per_frame=4; shm->ring_frames=RF; shm->timebase=(eta_timebase){1,1};
    eta_lap_init(&lap,T0,RF,RATE,shm->timebase); nxt=lap; eta_lap_next(&nxt,0); eta_anchor_publish(&shm->anchor,&lap,0);
    W.send=s0; W.send_on=s1;
    uint32_t pay0=1500-ETA_AUDIO_HDR, pay1=9000-ETA_AUDIO_HDR;
    stream_params p={.live=true,.epoch=1,.gen=7,.peer={1},.rate=RATE,.phys=ETA_SHM_PHYS_S16,.wire=ETA_FMT_S32_LE,.bpf_phys=4,.bpf_wire=8,
        .ppc=eta_packets_per_cycle(RATE,8,(uint16_t)pay0,500),.cap_frames=pay0/8,.n_more=1};
    p.more[0]=(member_params){false,3,9,{2},eta_packets_per_cycle(RATE,8,(uint16_t)pay1,500),pay1/8};
    stream_publish(&p);
    run(0,1000);
    assert(rx[0].fails==0 && !rx[1].have && rx[0].start==0);
    p.more[0].live=true; stream_publish(&p);   /* late joiner */
    run(1000,3000);
    printf("m0 frames %llu fails %d; m1 frames %llu fails %d start %llu base %llu joined %u; first-in-cycle %d/%d\n",
        (unsigned long long)rx[0].frames,rx[0].fails,(unsigned long long)rx[1].frames,rx[1].fails,(unsigned long long)rx[1].start,
        (unsigned long long)atomic_load(&W.base[1]),atomic_load(&W.joined[1]),order_first[0],order_first[1]);
    assert(rx[0].fails==0 && rx[1].fails==0 && rx[1].start==0 && atomic_load(&W.base[1])>0 && atomic_load(&W.joined[1])==10);
    /* first receiver leaves: the other plays on */
    p.out0=true; stream_publish(&p); uint64_t f0=rx[0].frames; run(3000,3100); assert(rx[0].frames==f0 && rx[1].fails==0);
    /* it rejoins with a new generation: positions from 0 again */
    p.out0=false; p.gen=11; stream_publish(&p); rx[0].have=false; run(3100,3200);
    assert(rx[0].fails==0 && rx[0].start==0 && rx[0].first==0 && atomic_load(&W.joined[0])==12);
    printf("all passed\n"); return 0;
}
