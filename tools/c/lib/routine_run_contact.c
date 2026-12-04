#include "routine_run_contact.h"
#include "routine_run_float.h"
#include "routine_run_priv.h"
#include <math.h>
#include <string.h>

typedef RrContactPose ContactPose;

static bool pose(RrMachine *m,RrWork *w,ContactPose *p)
{
    const char *keys[]={"pos.x","pos.y","scale.x","scale.y"};
    float *values[]={&p->x,&p->y,&p->sx,&p->sy};
    for(size_t i=0;i<4;i++) {
        if(calc_set_has(w->poisoned,calc_sym(keys[i]))) return false;
        CalcVal v=rrf_fget(m,w,keys[i]);
        if(v.kind!=CV_F32 || !isfinite(v.u.f)) return false;
        *values[i]=v.u.f;
    }
    CalcVal d=routine_run_work_get(w,calc_sym("disp_dir"));
    if(calc_set_has(w->poisoned,calc_sym("disp_dir")) || d.kind!=CV_INT || d.u.i<0 || d.u.i>1 || p->sx<=0 || p->sy<=0) return false;
    p->dir=d.u.i;
    return true;
}

static float overlap(const ContactPose *a,const ContactPose *b,const HitBox *ab,const HitBox *db)
{
    float d0=(float)routine_run_wrap(ab->x,16,true)*a->sx*1.6666666f;
    float d1=(float)routine_run_wrap(db->x,16,true)*b->sx*1.6666666f;
    if(a->dir) d0=-d0;
    if(b->dir) d1=-d1;
    d0+=a->x; d1+=b->x; d0=fabsf(d0-d1);
    d1=(float)routine_run_wrap(db->w,16,true)*b->sx*1.6666666f;
    if(d1==0.0f) return 0.0f;
    d1+=(float)routine_run_wrap(ab->w,16,true)*a->sx*1.6666666f;
    if(!(d1>d0)) return 0.0f;
    d0=-((float)routine_run_wrap(ab->y,16,true)*a->sy*2.142857f)+a->y;
    d1=-((float)routine_run_wrap(db->y,16,true)*b->sy*2.142857f)+b->y;
    d0=fabsf(d0-d1);
    d1=(float)routine_run_wrap(db->h,16,true)*b->sy*2.142857f;
    if(d1==0.0f) return 0.0f;
    d1+=(float)routine_run_wrap(ab->h,16,true)*a->sy*2.142857f;
    return d1>d0 ? d1-d0 : 0.0f;
}

/* 0: evaluated; 1: a frame box out of range; 2: a body box number out of range; 3: an attack box number out of range. */
static int contact_core(const ContactPose *ap, const ContactPose *bp, const FdPlDatCharData *ad, int64_t af,
                        const FdPlDatCharData *bd, int64_t bf, RrContact *out)
{
    memset(out,0,sizeof *out);
    if(!ad || !bd || af<0 || bf<0 || (uint64_t)af>=ad->frame_boxes.n || (uint64_t)bf>=bd->frame_boxes.n) return 1;
    const FrameBox *ab=&ad->frame_boxes.v[af], *db=&bd->frame_boxes.v[bf];
    int64_t attacks[]={ab->atck_box&0x1fff,routine_run_wrap(ab->atck_box2,16,true)>0 ? ab->atck_box2&0x1fff : 0};
    int64_t bodies[]={db->body_box0&0x1fff,db->body_box1&0x1fff,db->body_box2&0x1fff,db->body_box3&0x1fff};
    /* Check all indices before examining overlap: corrupt inactive
     * alternatives must not silently disappear from the source model. */
    for(size_t j=0;j<4;j++) if(bodies[j] && (uint64_t)bodies[j]>=bd->hit_boxes.n) return 2;
    for(size_t i=0;i<2;i++) if(attacks[i] && (uint64_t)attacks[i]>=ad->hit_boxes.n) return 3;
    for(size_t i=0;i<2;i++) {
        if(!attacks[i]) continue;
        for(size_t j=0;j<4;j++) {
            if(!bodies[j]) continue;
            float y=overlap(ap,bp,&ad->hit_boxes.v[attacks[i]],&bd->hit_boxes.v[bodies[j]]);
            if(y>out->overlap_y) {
                out->attack_box=attacks[i]; out->body_box=bodies[j];
                out->body_kind=(int64_t)j+1; out->overlap_y=y; out->attack_slot=(int)i+1;
            }
        }
        if(out->body_kind) break; /* first attack box has priority */
    }
    return 0;
}

RrStatus rr_contact_boxes(RrMachine *m,RrWork *a,RrWork *b,
                          const FdPlDatCharData *ad,int64_t af,
                          const FdPlDatCharData *bd,int64_t bf,RrContact *out)
{
    memset(out,0,sizeof *out);
    if(!a || !b || a==b || !ad || !bd || af<0 || bf<0 ||
       (uint64_t)af>=ad->frame_boxes.n || (uint64_t)bf>=bd->frame_boxes.n)
        return rr_unknown("contact requires distinct live poses and bounded frame boxes");
    ContactPose ap,bp;
    if(!pose(m,a,&ap) || !pose(m,b,&bp)) return rr_unknown("contact pose unknown");
    switch(contact_core(&ap,&bp,ad,af,bd,bf,out)) {
    case 2: return rr_unknown("contact body box index out of bounds");
    case 3: return rr_unknown("contact attack box index out of bounds");
    default: return RS_OK;
    }
}

bool rr_contact_poses(const RrContactPose *a, const RrContactPose *b, const FdPlDatCharData *ad, int64_t af,
                      const FdPlDatCharData *vd, int64_t vf, RrContact *out)
{
    return contact_core(a,b,ad,af,vd,vf,out)==0;
}
