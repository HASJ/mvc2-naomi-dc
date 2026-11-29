/* Ordinary throw preview: one close, non-escaping Ryu target.
 * The engine's catch eligibility is evaluated against actual source hit boxes.
 * Reviewed thrower routines are enumerated below. The victim's release
 * animation/physics are not part of the fighter-only timeline. */
#include "routine_run_priv.h"
#include "routine_run_float.h"
#include "constants.h"
#include "char_props.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

bool routine_run_ground_throw_supported(int64_t char_id, unsigned button)
{
    if (button != 1 && button != 2) return false;
    switch (char_id) {
    case 0x00: case 0x02: case 0x1e: case 0x23: case 0x30:
        return true;
    case 0x10: case 0x13: case 0x16: case 0x1b: case 0x21: case 0x24: case 0x27:
        return button == 1;
    case 0x20:
    case 0x01: case 0x06:
        return button == 2;
    default:
        return false;
    }
}

bool routine_run_air_throw_supported(int64_t char_id, unsigned button)
{
    switch (char_id) {
    case 0x00: case 0x28: case 0x08: case 0x31: return button == 2;
    case 0x01: case 0x0d: case 0x1c: case 0x26: return button == 1;
    case 0x02: case 0x13: case 0x23: case 0x27:
    case 0x10: case 0x1b: case 0x1e: case 0x20: return button == 1;
    case 0x1d: return button == 1;
    case 0x0f: case 0x24: case 0x2e: case 0x33:
    case 0x14: case 0x15: case 0x21: case 0x25: return button == 1;
    case 0x17: case 0x12: return button == 2;
    default: return false;
    }
}

static void put(RrWork *w, const char *name, int64_t v)
{
    calc_map_set(w->fields, calc_sym(name), calc_int(v));
}

static bool known(RrWork *w, const char *name, int64_t v)
{
    CalcSym s = calc_sym(name);
    return !calc_set_has(w->poisoned, s) && routine_run_val_eq(routine_run_work_get(w,s),calc_int(v));
}

static const FrameBox *row_box(const FdPlDatCharData *d, int64_t idx)
{
    if (idx < 0 || (uint64_t)idx >= d->rows.n) return NULL;
    int64_t n = d->rows.v[idx].box;
    return n >= 0 && (uint64_t)n < d->frame_boxes.n ? &d->frame_boxes.v[n] : NULL;
}

static const FrameBox *standing_box(const FdPlDatCharData *d, int64_t *idx)
{
    if (!frame_data_map_get(&d->start, frame_data_ga_key(0,0),idx) ||
        *idx < 0 || (uint64_t)*idx >= d->rows.n) return NULL;
    return row_box(d,*idx);
}

/* hit.c:354-378, both ordinary fighters have unit scale and ground y=0.
 * Attacker faces right at x=0, Ryu faces left at standing push-box contact. */
static bool overlap(const HitBox *a, const HitBox *b, float fx, float fy, float ex, float ey)
{
    /* HIT_BOX is four Sint16 values (pl_data.h). Match the game's
     * multiply/add order and half widths, including signed conversion. */
    float ax = (float)routine_run_wrap(a->x,16,true);
    float bx = (float)routine_run_wrap(b->x,16,true);
    float ay = (float)routine_run_wrap(a->y,16,true);
    float by = (float)routine_run_wrap(b->y,16,true);
    float aw = (float)routine_run_wrap(a->w,16,true) * 1.6666666f;
    float bw = (float)routine_run_wrap(b->w,16,true) * 1.6666666f;
    float ah = (float)routine_run_wrap(a->h,16,true) * 2.142857f;
    float bh = (float)routine_run_wrap(b->h,16,true) * 2.142857f;
    return aw != 0 && ah != 0 &&
        fabsf((-ax * 1.6666666f + fx) - (bx * 1.6666666f + ex)) <= aw+bw &&
        fabsf((-ay * 2.142857f + fy) - (-by * 2.142857f + ey)) <= ah+bh;
}

/* pl_sub.c:586-619, the ordinary standing push boxes have unit scale.
 * Place their inner edges at contact, with the two centers on the
 * correct sides. This does not require the fighters to interpenetrate
 * (the former fixed 50-world-unit separation could do so). */
static bool stance_contact(const FdPlDatCharData *d, const FdPlDatCharData *e,
                           unsigned fs, unsigned es, float *x)
{
    size_t i=CONST_PUSH_BOX_BASE+fs, k=CONST_PUSH_BOX_BASE+es;
    if (d->hit_boxes.n <= i || e->hit_boxes.n <= k) return false;
    const HitBox *a=&d->hit_boxes.v[i], *b=&e->hit_boxes.v[k];
    float aw=(float)routine_run_wrap(a->w,16,true)*1.6666666f;
    float bw=(float)routine_run_wrap(b->w,16,true)*1.6666666f;
    float ax=-(float)routine_run_wrap(a->x,16,true)*1.6666666f;
    float bx=(float)routine_run_wrap(b->x,16,true)*1.6666666f;
    if (!(aw > 0 && bw > 0)) return false;
    *x=nextafterf(ax-bx+aw+bw,INFINITY);
    return isfinite(*x) && *x>0.0f && *x<285.0f;
}

/* Before the throw, reproduce two ordinary jumps. Use the same
 * byte-counter/END semantics as rr_char_move, and the no-hop neutral
 * jump rates from chrmove.c. Only the throw itself is recorded. */
typedef struct { int64_t row; unsigned ctr; float y, sy, ay, x, sx, ax; unsigned direction; } ThrowJump;

static bool jump_advance(const FdPlDatCharData *d, ThrowJump *j)
{
    if (--j->ctr) return true;
    for (unsigned n=0;n<512;n++) {
        if (d->rows.v[j->row].end & 0x80) {
            if (!frame_data_map_get(&d->loop,j->row,&j->row)) return false;
        } else j->row++;
        if (j->row<0 || (uint64_t)j->row>=d->rows.n) return false;
        j->ctr=d->rows.v[j->row].ctr & 255;
        if (j->ctr) return true;
    }
    return false;
}

static bool jump_begin(const FdPlDatCharData *d, const CharPropsInts *rates,
                       const CharPropsInts *limits, unsigned direction, ThrowJump *j)
{
    if (d->char_id<0 || d->char_id>=59 || direction>2 || rates->n<(size_t)(12*d->char_id+4*direction+4) ||
        limits->n<(size_t)(2*d->char_id+2)) return false;
    const int64_t *p=rates->v+12*d->char_id+4*direction;
    const int64_t *lim=limits->v+2*d->char_id;
    if (p[0]<=0 || p[1]>=0 || lim[0]>0 || lim[1]<0 ||
        (!direction && (p[2] || p[3]))) return false;
    if (!frame_data_map_get(&d->start,frame_data_ga_key(1,direction),&j->row) ||
        j->row<0 || (uint64_t)j->row>=d->rows.n) return false;
    j->ctr=d->rows.v[j->row].ctr & 255;
    if (!j->ctr) return false;
    j->y=0; j->sy=(float)p[0]*2.142857f/256.0f; j->ay=(float)p[1]*2.142857f/256.0f;
    j->direction=direction;
    j->x=0; j->sx=-(float)p[2]*1.6666666f/256.0f; j->ax=-(float)p[3]*1.6666666f/256.0f;
    /* pl_jump_move clamps the right-facing fighter's x speed; it does
     * not accumulate acc.x in an ordinary unsteered jump. */
    float lo=-(float)lim[1]*1.6666666f/256.0f, hi=-(float)lim[0]*1.6666666f/256.0f;
    if (j->sx<lo) j->sx=lo;
    if (j->sx>hi) j->sx=hi;
    /* pl_main.c act_jump: advance takeoff until the low nibble clears. */
    if (!(d->rows.v[j->row].ftype & 255)) return true;
    for (unsigned i=0;i<512;i++) {
        if (!jump_advance(d,j)) return false;
        if (!(d->rows.v[j->row].ftype & 15)) return true;
    }
    return false;
}

/* An alternate neutral-jump pair must satisfy actual throw-box reach.
 * The complete catch eligibility and character's dispatch are still
 * executed by rr_ground_throw_start after the pair is selected. */
static bool jump_reaches(const FdPlDatCharData *d, const FdPlDatCharData *e,
                         const ThrowJump *f, const ThrowJump *v, float contact_x)
{
    const FrameBox *a=row_box(d,f->row), *b=row_box(e,v->row);
    if (!a || !b || !(a->atck_box2 & 0x8000)) return false;
    size_t ai=(uint64_t)a->atck_box2 & 0x1fff;
    if (ai>=d->hit_boxes.n) return false;
    int64_t boxes[]={routine_run_wrap(b->catch_box,16,true),routine_run_wrap(b->catch_box2,16,true)};
    if (boxes[0]<0) return false;
    for (size_t i=0;i<2;i++) {
        if (boxes[i]<=0) continue;
        if ((uint64_t)boxes[i]>=e->hit_boxes.n) return false;
        if (overlap(&d->hit_boxes.v[ai],&e->hit_boxes.v[boxes[i]],0,f->y,contact_x,v->y))
            return true;
    }
    return false;
}

static size_t jump_ascending(const FdPlDatCharData *d, ThrowJump j, ThrowJump *out)
{
    size_t n=0;
    while (n<120 && jump_advance(d,&j)) {
        j.y+=j.sy; j.sy+=j.ay;
        if (j.sy<=0 || j.y<=0) break;
        out[n++]=j;
    }
    return n;
}

/* Only these source catch checks permit low airborne entry. */
static bool low_air_catch(int64_t id)
{
    return id==0x0f || id==0x2e || id==0x33 || id==0x14;
}

static size_t jump_flight(const FdPlDatCharData *d, ThrowJump j, ThrowJump *out)
{
    size_t n=0;
    while (n<120 && jump_advance(d,&j)) {
        j.y+=j.sy; j.sy+=j.ay; j.x+=j.sx;
        if (j.y<=0) break;
        out[n++]=j;
    }
    return n;
}

static bool jump_pair(const FdPlDatCharData *d, const FdPlDatCharData *e, const char *root,
                      float *contact, ThrowJump *f, ThrowJump *v)
{
    float contact_x=*contact;
    CharPropsInts rates={0}, limits={0}; SrcPatchErr err={0};
    bool ok=root && char_props_table_values(root,"src/chrmove.c","jump_spd_tbl",&rates,&err) &&
        char_props_table_values(root,"src/chrmove.c","jump_limit_tbl",&limits,&err) &&
        jump_begin(d,&rates,&limits,0,f) && jump_begin(e,&rates,&limits,0,v);
    ThrowJump forward={0};
    bool can_approach=ok && jump_begin(d,&rates,&limits,1,&forward) && forward.sx>0;
    src_patch_err_free(&err); VEC_FREE(&rates); VEC_FREE(&limits);
    if (!ok) return false;
    ThrowJump start_f=*f,start_v=*v;
    /* Preserve the original synchronized pair whenever it has reach. */
    for (unsigned n=0;n<120;n++) {
        if (!jump_advance(d,f) || !jump_advance(e,v)) break;
        f->y+=f->sy; f->sy+=f->ay; v->y+=v->sy; v->sy+=v->ay;
        if (f->sy<=0 || v->y<=0) break;
        if (f->y>64.0f*2.142857f) {
            if (jump_reaches(d,e,f,v,contact_x)) return true;
            break;
        }
    }
    /* The fighters may leave the ground on different ticks. Enumerate
     * attainable ascending poses at unchanged horizontal clearance,
     * ordered by smallest airborne time difference. */
    ThrowJump fs[120],vs[120];
    size_t nf=jump_ascending(d,start_f,fs), nv=jump_ascending(e,start_v,vs);
    for (size_t offset=0;offset<120;offset++) {
        for (size_t i=0;i<nf;i++) {
            if (fs[i].y<=64.0f*2.142857f) continue;
            if (i+offset<nv && jump_reaches(d,e,&fs[i],&vs[i+offset],contact_x)) {
                *f=fs[i]; *v=vs[i+offset]; return true;
            }
            if (offset && i>=offset && i-offset<nv &&
                jump_reaches(d,e,&fs[i],&vs[i-offset],contact_x)) {
                *f=fs[i]; *v=vs[i-offset]; return true;
            }
        }
    }
    /* Keep the established scenario set for earlier reviewed routes. */
    if (d->char_id!=0x0f && d->char_id!=0x17 && d->char_id!=0x24 &&
        d->char_id!=0x2e && d->char_id!=0x33 && d->char_id!=0x14 &&
        d->char_id!=0x15 && d->char_id!=0x21 && d->char_id!=0x25 &&
        d->char_id!=0x12) return false;
    /* Try further actual neutral-jump poses, including descent and, for
     * the catch checks without a height restriction, low altitude. */
    float min_y=low_air_catch(d->char_id)?0.0f:64.0f*2.142857f;
    nf=jump_flight(d,start_f,fs); nv=jump_flight(e,start_v,vs);
    for (size_t offset=0;offset<120;offset++) for (size_t i=0;i<nf;i++) {
        if (fs[i].y<=min_y) continue;
        if (i+offset<nv && jump_reaches(d,e,&fs[i],&vs[i+offset],contact_x)) {
            *f=fs[i]; *v=vs[i+offset]; return true;
        }
        if (offset && i>=offset && i-offset<nv &&
            jump_reaches(d,e,&fs[i],&vs[i-offset],contact_x)) {
            *f=fs[i]; *v=vs[i-offset]; return true;
        }
    }
    /* A forward jump can close the extra standing/takeoff clearance.
     * The opponent remains in a neutral jump. Choose an initial separation
     * at least as large as every mixed-stance clearance, then approach
     * monotonically without crossing the airborne push-box contact. */
    float air_contact;
    if (!can_approach || !stance_contact(d,e,2,2,&air_contact)) return false;
    nf=jump_flight(d,forward,fs);
    for (size_t i=0;i<nf;i++) for (size_t j=0;j<nv;j++) {
        if (fs[i].y<=min_y) continue;
        /* Ryu must already be airborne when forward motion begins, so
         * at no prior moving tick can mixed-stance boxes overlap. */
        if (j<i) continue;
        float initial=fmaxf(contact_x,air_contact+fs[i].x);
        if (initial>=285.0f) continue;
        float separation=nextafterf(initial-fs[i].x,INFINITY);
        if (separation<air_contact) continue;
        if (jump_reaches(d,e,&fs[i],&vs[j],separation)) {
            *contact=separation; *f=fs[i]; *v=vs[j]; return true;
        }
    }
    return false;
}

RrStatus rr_ground_throw_check(RrMachine *m, CalcVal *out)
{
    RrWork *f=m->fighter,*e=m->preview_throw_target;
    const FdPlDatCharData *d=m->data,*ed=m->preview_throw_data;
    unsigned stance=m->preview_throw_air?2:m->preview_throw_crouch?1:0;
    unsigned victim_stance=m->preview_throw_air?2:0;
    int64_t act=m->preview_throw_air?3:0;
    const FrameBox *a=row_box(d,f->cur), *b=row_box(ed,e->cur);
    *out=calc_int(0);
    if (!m->preview_throw_air) {
        int64_t row, erow;
        if (!(m->preview_throw_crouch ? frame_data_map_get(&d->start,frame_data_ga_key(3,1),&row) :
            standing_box(d,&row)!=NULL) || !standing_box(ed,&erow) || f->cur != row || e->cur != erow)
            return rr_unknown("ground throw requires known entry rows");
    }
    /* hit.c:287-345, explicit VS_FIGHT with CTRL_NO_THROW clear. */
    if (!a || !b ||
        !known(f,"catch_atck_ng_timer",0) || !known(f,"pl_stance",stance) ||
        !known(f,"disp_dir",1) || !known(e,"disp_dir",0) ||
        !known(e,"pl_type",0) || !known(e,"pl_stance",victim_stance) ||
        !known(e,"be_flag",1) || !known(e,"vital_new",144) ||
        !known(e,"nml_catch_ng_timer",0) || !known(e,"dm_flag",-128) ||
        !known(e,"change_req",0) || !known(e,"team_no",0) ||
        !known(e,"catch_cnt",0) || !known(e,"routine_1",0) ||
        !known(e,"act_st",act)) return rr_unknown("throw eligibility is unknown");
    CalcVal fx=rrf_fget(m,f,"pos.x"), fy=rrf_fget(m,f,"pos.y"),
            ex=rrf_fget(m,e,"pos.x"), ey=rrf_fget(m,e,"pos.y"), gy=rrf_fget(m,e,"ground_y");
    if (fx.kind!=CV_F32 || fy.kind!=CV_F32 || ex.kind!=CV_F32 || ey.kind!=CV_F32 || gy.kind!=CV_F32)
        return rr_unknown("throw reach requires known fighter and victim positions");
    if ((!m->preview_throw_air && !(ey.u.f < gy.u.f + 15.0f*2.142857f)) ||
        !(a->atck_box2 & 0x8000)) return RS_OK;
    uint64_t ai=(uint64_t)a->atck_box2 & 0x1fff;
    if (ai >= d->hit_boxes.n) return rr_unknown("throw reach box is out of bounds");
    int64_t boxes[]={routine_run_wrap(b->catch_box,16,true),routine_run_wrap(b->catch_box2,16,true)};
    if (boxes[0] < 0) return rr_unknown("invalid primary victim catch box");
    for (size_t i=0;i<2;i++) {
        if (boxes[i] <= 0) continue;
        if ((uint64_t)boxes[i] >= ed->hit_boxes.n) return rr_unknown("victim catch box is out of bounds");
        if (overlap(&d->hit_boxes.v[ai],&ed->hit_boxes.v[boxes[i]],fx.u.f,fy.u.f,ex.u.f,ey.u.f)) {
            *out=routine_run_val_work(e);
            break;
        }
    }
    return RS_OK;
}

RrStatus rr_ground_throw_start(RrMachine *m, const RrRunOpts *opts)
{
    bool air=opts->airborne==1;
    bool crouch=!air && opts->preview_throw_button==2 &&
        ((m->data->char_id==1 && opts->preview_throw_no==2) ||
         (m->data->char_id==6 && opts->preview_throw_no==1));
    if (!m->preview || !opts->preview_throw_opponent || opts->preview_throw_opponent->char_id != 0 ||
        !(air ? routine_run_air_throw_supported(m->data->char_id, opts->preview_throw_button) :
                routine_run_ground_throw_supported(m->data->char_id, opts->preview_throw_button)) ||
        opts->preview_throw_no < 0 || opts->preview_throw_no > 63 ||
        (!air && (m->data->char_id==1 || m->data->char_id==6) && !crouch))
        return rr_unknown("unsupported ground throw scenario");
    RrWork *f=m->fighter;
    RrWork *e=routine_run_work_new(m->arena,calc_sym("throw_target"),NULL);
    m->preview_throw_target=e;
    m->preview_throw_air=air;
    m->preview_throw_crouch=crouch;
    m->preview_throw_data=opts->preview_throw_opponent;
    VEC_PUSH(&m->works,e);
    float contact_x;
    if (!stance_contact(m->data,m->preview_throw_data,air?2:crouch?1:0,air?2:0,&contact_x))
        return rr_unknown("no valid push-box contact scenario");
    if (crouch) {
        float x;
        if (!stance_contact(m->data,m->preview_throw_data,0,0,&x))
            return rr_unknown("no valid crouch transition spacing");
        if (x>contact_x) contact_x=x;
    }
    /* Neutral jumps cannot begin with interpenetrating standing boxes.
     * Also leave clearance during either fighter's takeoff. */
    if (air) for (unsigned fs=0;fs<=2;fs+=2) for (unsigned es=0;es<=2;es+=2) {
        float x;
        if (!stance_contact(m->data,m->preview_throw_data,fs,es,&x))
            return rr_unknown("no valid paired jump takeoff spacing");
        if (x>contact_x) contact_x=x;
    }
    int64_t fr,er;
    ThrowJump fj={0},ej={0};
    if (air) {
        if (!jump_pair(m->data,m->preview_throw_data,opts->preview_source_root,&contact_x,&fj,&ej))
            return rr_unknown("no valid paired jump for air throw");
        fr=fj.row; er=ej.row;
    } else if (!(crouch ? frame_data_map_get(&m->data->start,frame_data_ga_key(3,1),&fr) :
                 standing_box(m->data,&fr)!=NULL) || !standing_box(m->preview_throw_data,&er))
        return rr_unknown("standing animation missing for throw");
    if (fr > INT32_MAX || er > INT32_MAX) return rr_unknown("standing row index is out of bounds");
    RrStatus st = rr_load_row(m,f,(int32_t)fr);
    if (st != RS_OK) return st;
    e->cur=(int32_t)er;
    const char *zeros[]={"routine_1","routine_2","routine_3","act_st","pl_stance","catch_atck_ng_timer","catch_flag"};
    for(size_t i=0;i<sizeof zeros/sizeof *zeros;i++){put(f,zeros[i],0);put(e,zeros[i],0);}
    if (crouch) {put(f,"pl_stance",1);put(f,"act_st",6);}
    if (air) {
        /* Initialize the normal-speed clamp from the same source table used
         * by pl_jump_move. The paired jump below supplies the actual pose
         * and velocity, rather than restarting the jump at throw entry. */
        if (m->data->char_id == 0x28) {
            put(f,"pl_dir",1);
            if ((st=rrf_preview_jump_start(m,opts->preview_source_root,0))!=RS_OK) return st;
        }
        put(f,"pl_stance",2);put(e,"pl_stance",2);
        put(f,"act_st",3);put(e,"act_st",3);
        put(f,"cg_ctr",routine_run_wrap(fj.ctr,8,true));
        put(f,"jump_dir",(int)fj.direction-1);put(f,"sjump_flag",0);
    }
    put(f,"pl_dir",1);put(f,"disp_dir",1);
    put(e,"pl_dir",0);put(e,"disp_dir",0);
    put(e,"pl_type",0);put(e,"work_no",1);put(e,"pl_no",1);
    put(e,"be_flag",1);put(e,"vital_new",144);put(e,"dm_flag",-128);
    put(e,"nml_catch_ng_timer",0);put(e,"change_req",0);put(e,"team_no",0);
    put(e,"catch_cnt",0);put(e,"catch_dm_cnt",0);put(e,"dm_elem",0);
    put(e,"cpu_flag",0);
    /* pl_nml_atck_ck, pl_act.c: heavy normal with forward held. */
    put(f,"atck_lever",crouch?0x1800:0x0800);put(f,"atck_pk",opts->preview_throw_button-1);
    put(f,"atck_level",1);put(f,"nml_no",2);
    CalcVal fv=routine_run_val_work(f),ev=routine_run_val_work(e),out;
    calc_map_set(f->fields,calc_sym("target_w"),ev);
    calc_map_set(e->fields,calc_sym("target_w"),fv);
    if ((st=rrf_fset(m,f,"pos.x",calc_f32(0)))!=RS_OK ||
        (st=rrf_fset(m,e,"pos.x",calc_f32(contact_x)))!=RS_OK ||
        (st=rrf_fset(m,f,"pos.y",calc_f32(fj.y)))!=RS_OK ||
        (st=rrf_fset(m,e,"pos.y",calc_f32(ej.y)))!=RS_OK ||
        (st=rrf_fset(m,e,"ground_y",calc_f32(0)))!=RS_OK ||
        (st=rrf_fset(m,f,"ground_y",calc_f32(0)))!=RS_OK) return st;
    if (air && ((st=rrf_fset(m,f,"spd.y",calc_f32(fj.sy)))!=RS_OK ||
        (st=rrf_fset(m,f,"acc.y",calc_f32(fj.ay)))!=RS_OK ||
        (st=rrf_fset(m,f,"spd.x",calc_f32(fj.sx)))!=RS_OK ||
        (st=rrf_fset(m,f,"acc.x",calc_f32(fj.ax)))!=RS_OK)) return st;
    char name[32];
    snprintf(name,sizeof name,"pl%02x_catch_ck",(unsigned)m->data->char_id);
    if ((st=routine_run_call(m,f,calc_sym(name),&fv,1,&out))!=RS_OK) return st;
    CalcVal n=routine_run_work_get(f,calc_sym("catch_no"));
    if (!routine_run_is_work(out) || out.u.work != e || n.kind != CV_INT ||
        calc_set_has(f->poisoned,calc_sym("catch_no")) || (n.u.i & 63)!=opts->preview_throw_no)
        return rr_unknown("catch check did not select the requested grounded throw");
    /* pl_act.c:633-660: link the distinct works before the character
     * initializer, then enter PL_CATCH and PL_CAUGHT. */
    calc_map_set(f->fields,calc_sym("catch_w"),ev);
    calc_map_set(e->fields,calc_sym("catch_w"),fv);
    calc_map_set(f->fields,calc_sym("catch_pair.w"),ev);
    calc_map_set(e->fields,calc_sym("catch_pair.w"),fv);
    snprintf(name,sizeof name,"pl%02x_catch_set",(unsigned)m->data->char_id);
    if ((st=routine_run_call(m,f,calc_sym(name),&fv,1,&out))!=RS_OK) return st;
    put(f,"routine_1",1);put(f,"routine_2",0);put(f,"routine_3",0);put(f,"catch_flag",1);
    put(f,"old_act_st",air?3:crouch?6:0);put(f,"act_st",30);put(f,"team_type",0);put(f,"dm_flag",0);
    put(e,"catch_no",n.u.i);put(e,"routine_1",2);put(e,"old_act_st",air?3:0);put(e,"act_st",31);
    put(e,"catch_type",0);put(e,"routine_2",0);put(e,"routine_3",0);
    put(e,"catch_grip_old",-1);put(e,"hit_stop",0);put(e,"renda_cnt",0);
    put(e,"fly_flag",0);put(e,"dm_elem_old",0);put(e,"dm_elem",0);
    put(e,"ukemi_flag",120);put(e,"catch_dm_cnt",2);
    put(e,"dm_flag",0);
    return RS_OK;
}

/* pl_dmg.c:2040,2229: a held hit updates the victim's damage
 * bookkeeping, but unlike pl_damage does not install hit stop. In the
 * reviewed unboosted, standard-damage scenario the nominal hit damage
 * bounds actual damage (chrdef.c:110-146; pl_dmg.c:430-469).
 * Retain the bound only to exclude KO; do not expose it as exact health. */
RrStatus rr_ground_throw_damage(RrMachine *m)
{
    RrWork *f=m->fighter,*e=m->preview_throw_target;
    if (!e || !m->preview_fresh_main || m->preview_throw_released ||
        !known(e,"routine_1",2) || !known(e,"catch_type",0))
        return rr_unknown("held hit outside reviewed catch");
    switch (m->data->char_id) {
    case 0x14: case 0x15: case 0x21: case 0x25: break;
    case 0x01:
        if (m->preview_throw_crouch) break;
        return rr_unknown("unreviewed held-hit route");
    default: return rr_unknown("unreviewed held-hit route");
    }
    CalcVal at=routine_run_work_get(e,calc_sym("atck_no"));
    CalcVal owner=routine_run_work_get(e,calc_sym("catch_w"));
    if (at.kind!=CV_INT || calc_set_has(e->poisoned,calc_sym("atck_no")) ||
        calc_set_has(e->poisoned,calc_sym("catch_w")) ||
        !routine_run_is_work(owner) || owner.u.work!=f)
        return rr_unknown("unknown held-hit damage source");
    const HitData *hit=frame_data_hit(m->data,at.u.i & 0x7f);
    if (!hit || hit->damage<0 || hit->damage>=144-m->preview_throw_damage_bound ||
        hit->catch_ng_time || (hit->atck_kind & 0x20))
        return rr_unknown("held hit requires additional damage context");
    m->preview_throw_damage_bound+=hit->damage;
    const char *fields[]={"vital_new","vital_red","vital_dm","combo_damage",
        "dm_kind","dm_no","dm_lv","dm_dir","dm_atck_no","dm_at_w","hit_data_adrs",
        "dm_guard_type","dm_recover_time","dm_down_time","stun_cnt","stun_reset_timer","snap_partner"};
    for(size_t i=0;i<sizeof fields/sizeof *fields;i++)
        calc_set_add(e->poisoned,calc_sym(fields[i]));
    return RS_OK;
}

RrStatus rr_ground_throw_tick(RrMachine *m)
{
    RrWork *f=m->fighter,*e=m->preview_throw_target;
    if (m->preview_throw_released) return RS_OK;
    CalcVal type=routine_run_work_get(e,calc_sym("catch_type"));
    if (type.kind!=CV_INT || calc_set_has(e->poisoned,calc_sym("catch_type")))
        return rr_unknown("unknown caught target release type");
    /* pl_caught: neutral target never escapes. The reviewed hold routines
     * only call catch_pos_set (pl_dm.c:39); the victim pose and position are
     * table-dependent and must not be used to drive the thrower's clock.
     * The preview displays the thrower alone. */
    if (!type.u.i) {
        /* pl_catch_escape, escape_init/escape_first_ck/escape_wait
         * (pl_act.c:424-466). No CPU, no buttons or directional input. */
        if (known(f,"hit_stop",0)) {
            if (known(e,"routine_3",0)) { put(e,"routine_3",1); put(e,"escape_timer",4); }
            if (known(e,"routine_3",1)) {
                CalcVal timer=routine_run_work_get(e,calc_sym("escape_timer"));
                if (timer.kind!=CV_INT || timer.u.i<=0) return rr_unknown("unknown victim escape timer");
                put(e,"escape_timer",timer.u.i-1);
                if(timer.u.i==1) put(e,"routine_3",2);
            }
        }
        if (known(f,"hit_stop",0)) {
            if (!known(f,"catch_flag",1)) return rr_unknown("victim no longer held by thrower");
            put(f,"catch_flag",0);
        }
        /* Grip lookup uses a victim-specific DAT catch-position table.
         * It does not alter the reviewed thrower's animation, but may
         * alter spatial fields and priority. Do not leave a stale pose
         * or coordinates accessible to an edited character routine. */
        CalcVal grip=routine_run_work_get(f,calc_sym("cg_rival"));
        if (grip.kind!=CV_INT || calc_set_has(f->poisoned,calc_sym("cg_rival")))
            return rr_unknown("unknown throw grip");
        put(e,"catch_grip_old",grip.u.i & 255);
        e->cur=-1;
        calc_set_add(e->poisoned,calc_sym("pos"));
        calc_set_add(e->poisoned,calc_sym("disp_dir"));
        calc_set_add(e->poisoned,calc_sym("char_no.b.no"));
        calc_set_add(e->poisoned,calc_sym("prio"));
        calc_set_add(f->poisoned,calc_sym("pos.x"));
        calc_set_add(f->poisoned,calc_sym("prio"));
        /* PL24's ordinary punch hold selects catch_em_pos_set0 when
         * cg_flag1 is set (s_pl24.c:3545). This helper moves the
         * thrower's y as well. Neither coordinate may then be assumed. */
        if (m->data->char_id == 0x24) {
            CalcVal flag = routine_run_work_get(f,calc_sym("cg_flag1"));
            if (flag.kind != CV_INT || calc_set_has(f->poisoned,calc_sym("cg_flag1")))
                return rr_unknown("unknown PL24 grip positioning mode");
            if (flag.u.i) calc_set_add(f->poisoned,calc_sym("pos.y"));
        }
        return RS_OK;
    }
    if (known(e,"routine_2",0)) {
        CalcVal at=routine_run_work_get(e,calc_sym("atck_no"));
        /* caught_blow_init, caught_slam_init and caught_slam_hard_init
         * fetch hit data from catch_w, not dm_hit_w. Some ordinary air
         * throws set only the victim attack number (PL01, PL0D). */
        CalcVal dm=routine_run_work_get(e,calc_sym("catch_w"));
        if (at.kind!=CV_INT || calc_set_has(e->poisoned,calc_sym("atck_no")) ||
            calc_set_has(e->poisoned,calc_sym("catch_w")) ||
            !routine_run_is_work(dm) || dm.u.work!=f)
            return rr_unknown("throw release has unknown damage source");
        const HitData *hit=frame_data_hit(m->data,at.u.i & 0x7f);
        /* Standard damage and handicap, fresh full-health human Ryu,
         * no bonuses, no combo scaling. chrdef.c:110-146 gives unit
         * multipliers; KO or fly-screen requires additional clocks. */
        if (!hit || (type.u.i!=1 && type.u.i!=2 && type.u.i!=3 && type.u.i!=11) || hit->damage<0 ||
            hit->damage>=144-m->preview_throw_damage_bound || (hit->damage_type & 0x20) ||
            hit->hit_stop<0 || hit->hit_stop>127)
            return rr_unknown("unmodeled caught release");
        /* caught_blow_init, caught_slam_init, caught_down and
         * caught_slam_hard_init (pl_main.c:1957,2123,2240,2547).
         * Slam and down releases install hit stop; caught_down
         * increments catch_cnt by two. */
        put(e,"routine_2",1);put(e,"catch_cnt",type.u.i==3?2:1);put(e,"pl_stance",2);
        if(type.u.i==2 || type.u.i==3 || type.u.i==11){put(f,"hit_stop",hit->hit_stop);put(e,"hit_stop",hit->hit_stop);}
        m->preview_throw_released=true;
        /* Release movement, damage bookkeeping and victim animation are
         * outside this fighter-only preview; later reads must be unknown. */
        calc_set_add(e->poisoned,calc_sym("routine_1"));
        calc_set_add(e->poisoned,calc_sym("routine_2"));
        calc_set_add(e->poisoned,calc_sym("catch_type"));
        calc_set_add(e->poisoned,calc_sym("pl_stance"));
        calc_set_add(e->poisoned,calc_sym("vital_new"));
        calc_set_add(e->poisoned,calc_sym("dm_flag"));
        calc_set_add(e->poisoned,calc_sym("catch_cnt"));
        calc_set_add(f->poisoned,calc_sym("dm_flag"));
        calc_set_add(f->poisoned,calc_sym("catch_ng_timer"));
    }
    return RS_OK;
}
