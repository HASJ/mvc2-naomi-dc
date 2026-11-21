#ifdef HOST_PORT
#ifdef TARGET_DC
#include "player.h"
#include "mvc2_training_api.h"

#define TR_CLOSE_GAP 120.0f
#define TR_DEG_ANG( n ) ( ( Sint32 )( ( n ) * 65536.0f / 360.0f + 0.5f ) & 0xffff )

extern void training_restart_host( void ) ;
extern Uint32 stream_started_count( void ) ;
extern Sint32 stream_is_playing( void ) ;
extern void scr_eye_x_set( int no, int spd ) ;
extern void scr_target_x_set( int no, int spd ) ;
extern void scr_edge_set( void ) ;
extern void sys_set_load( void ) ;
extern void training_rule_set_host( void ) ;
extern Uint8 dm_hit_rate_tbl[][20] ;
extern int pl_team_active_tag_lockout_get( int work_no ) ;
extern int pl_team_counter_tag_used_get( int work_no ) ;
extern int pl_team_active_tag_pending_get( int side ) ;
extern void pl_bounce_used_get( int work_no, int *gb, int *wb ) ;

static int tr_req = 0 ;
static int tr_swap = 0 ;
static int tr_place_pending = 0 ;
static int tr_seen_not_fight = 0 ;

static int tr_combo_dmg[2] = { 0, 0 } ;
static int tr_last_dmg[2] = { 0, 0 } ;
static unsigned char tr_last_chip[2] = { 0, 0 } ;
static unsigned char tr_combo_sealed[2] = { 1, 1 } ;

void training_note_combo_reset_host( int at_side )
{
	if( at_side >= 0 && at_side <= 1 ) tr_combo_sealed[at_side] = 1 ;
}

void training_note_damage_host( int at_side, int dmg, int is_chip )
{
	if( at_side < 0 || at_side > 1 || dmg < 0 ) return ;
	tr_last_dmg[at_side] = dmg ;
	tr_last_chip[at_side] = is_chip ? 1 : 0 ;
	if( !is_chip ){
		if( tr_combo_sealed[at_side] ){
			tr_combo_dmg[at_side] = 0 ;
			tr_combo_sealed[at_side] = 0 ;
		}
		tr_combo_dmg[at_side] += dmg ;
	}
}

static int dc_training_reset_pending( void )
{
	return tr_req || tr_place_pending ;
}

static int dc_training_state( void )
{
	if( Sys == NULL || Sys->home_mode != HOME_TRAINING || Sys->task_no != 2 ){
		return MVC2_TRAINING_OFF ;
	}
	if( Sys->task_step == 1 && Sys->scene_no == 2 && Sys->routine_0 == 3 &&
	    vs_sys_work.vs_st == VS_FIGHT && pause_work.pause_flag == 0 &&
	    !dc_training_reset_pending() ){
		return MVC2_TRAINING_FIGHT ;
	}
	return MVC2_TRAINING_MODE ;
}

static void dc_training_request_reset( int place, int swap )
{
	if( dc_training_state() != MVC2_TRAINING_FIGHT ) return ;
	if( dc_training_reset_pending() ) return ;
	if( place < MVC2_TRAINING_PLACE_CENTER || place > MVC2_TRAINING_PLACE_RIGHT ) return ;
	tr_req = place + 1 ;
	tr_swap = swap ? 1 : 0 ;
}

static void training_place_points( int place, int swap )
{
	int player = ( Sys->play_side & 1 ) ? 0 : 1 ;
	int dummy = 1 - player ;
	PLAYER_WORK *pw = vs_sys_work.team_w[player][0] ;
	PLAYER_WORK *dw = vs_sys_work.team_w[dummy][0] ;
	float wl = scr_work.stage_left + 35.0f ;
	float wr = scr_work.stage_right - 35.0f ;
	float px, dx ;

	if( place == MVC2_TRAINING_PLACE_LEFT ){
		dx = wl ;
		px = wl + TR_CLOSE_GAP ;
	} else if( place == MVC2_TRAINING_PLACE_RIGHT ){
		dx = wr ;
		px = wr - TR_CLOSE_GAP ;
	} else {
		px = -DOT_X( 128.0f ) ;
		dx = DOT_X( 128.0f ) ;
	}
	if( pw != NULL ){
		pw->pos.x = swap ? dx : px ;
		pw->spd.x = 0.0f ;
	}
	if( dw != NULL ){
		dw->pos.x = swap ? px : dx ;
		dw->spd.x = 0.0f ;
	}
	{
		float cx = ( px + dx ) * 0.5f ;
		float min_cx = scr_work.stage_left + 285.0f ;
		float max_cx = scr_work.stage_right - 285.0f ;

		if( cx < min_cx ) cx = min_cx ;
		if( cx > max_cx ) cx = max_cx ;
		scr_work.eye_goal.x = cx ;
		scr_work.target_goal.x = cx ;
		scr_eye_x_set( 0, 1 ) ;
		scr_target_x_set( 0, 1 ) ;
		scr_edge_set() ;
	}
}

int training_host_frame( void )
{
	if( Sys == NULL || Sys->home_mode != HOME_TRAINING || Sys->task_no != 2 ){
		tr_req = 0 ;
		tr_swap = 0 ;
		tr_place_pending = 0 ;
		tr_seen_not_fight = 0 ;
		return 0 ;
	}
	if( tr_req && vs_sys_work.vs_st == VS_FIGHT ){
		tr_place_pending = tr_req ;
		tr_req = 0 ;
		tr_seen_not_fight = 0 ;
		tr_combo_dmg[0] = tr_combo_dmg[1] = 0 ;
		tr_last_dmg[0] = tr_last_dmg[1] = 0 ;
		tr_last_chip[0] = tr_last_chip[1] = 0 ;
		tr_combo_sealed[0] = tr_combo_sealed[1] = 1 ;
		training_restart_host() ;
		return 1 ;
	}
	if( tr_place_pending ){
		if( vs_sys_work.vs_st != VS_FIGHT ){
			tr_seen_not_fight = 1 ;
		} else if( tr_seen_not_fight ){
			training_place_points( tr_place_pending - 1, tr_swap ) ;
			tr_place_pending = 0 ;
			tr_seen_not_fight = 0 ;
		}
	}
	return 0 ;
}

static void dc_training_get_points( MVC2_TRAINING_POINTS *out )
{
	int side ;

	if( out == NULL ) return ;
	memset( out, 0, sizeof( *out ) ) ;
	if( dc_training_state() != MVC2_TRAINING_FIGHT ) return ;
	for( side = 0 ; side < 2 ; side ++ ){
		PLAYER_WORK *pl_w = vs_sys_work.team_w[side][0] ;
		if( pl_w != NULL ){
			out->x[side] = pl_w->pos.x ;
			out->y[side] = pl_w->pos.y ;
			out->dir[side] = ( signed char )pl_w->pl_dir ;
		}
	}
	out->stage_left = scr_work.stage_left ;
	out->stage_right = scr_work.stage_right ;
}

/* the side's point character is free on the ground and not attacking */
static int dc_training_side_idle( int side )
{
	PLAYER_WORK *pw ;

	if( side < 0 || side > 1 || dc_training_state() != MVC2_TRAINING_FIGHT ) return 0 ;
	pw = vs_sys_work.team_w[side][0] ;
	if( pw == NULL ) return 0 ;
	return pw->routine_0 == PL_FIGHT && pw->routine_1 == PL_NORM &&
	       ( pw->act_st == N_STAND || pw->act_st == N_CROUCHING ) &&
	       pw->guard_timer == 0 && pw->hit_stop <= 0 ;
}

/* version, flags (1: the training menu's settings follow), the options, the button config, the training menu's */
#define TR_SETTINGS_VERSION 1
#define TR_SETTINGS_BYTES ( 2 + ( int )sizeof( OPTION_WORK ) + 24 + 11 )

static int dc_training_get_settings( unsigned char *out, int cap )
{
	TRAINING_WORK *tw = &training_work ;
	int i, j, n = 0 ;

	if( out == NULL || cap < TR_SETTINGS_BYTES || Sys == NULL ) return 0 ;
	out[n ++] = TR_SETTINGS_VERSION ;
	out[n ++] = ( unsigned char )( Sys->home_mode == HOME_TRAINING ? 1 : 0 ) ;
	memcpy( out + n, &option_w, sizeof( OPTION_WORK ) ) ;
	n += ( int )sizeof( OPTION_WORK ) ;
	for( i = 0 ; i < 2 ; i ++ ){
		for( j = 0 ; j < 6 ; j ++ ){
			out[n ++] = ( unsigned char )( button_cfg[i][j] & 0xff ) ;
			out[n ++] = ( unsigned char )( button_cfg[i][j] >> 8 ) ;
		}
	}
	out[n ++] = ( unsigned char )tw->dummy_mode ;
	out[n ++] = ( unsigned char )tw->stance ;
	out[n ++] = ( unsigned char )tw->dummy_guard ;
	out[n ++] = ( unsigned char )tw->dummy_air_recover ;
	out[n ++] = ( unsigned char )tw->dummy_change ;
	out[n ++] = ( unsigned char )tw->damage_disp ;
	out[n ++] = ( unsigned char )tw->renda_level ;
	out[n ++] = ( unsigned char )tw->damage_level ;
	out[n ++] = ( unsigned char )tw->game_speed ;
	out[n ++] = ( unsigned char )tw->auto_gauge ;
	out[n ++] = ( unsigned char )tw->delay_hyper_free ;
	return n ;
}

/* the options as sys_set_load reads them (like the versus carry, system.c), then the training menu's over them */
static void dc_training_set_settings( const unsigned char *in, int len )
{
	TRAINING_WORK *tw = &training_work ;
	OPTION_WORK *ow = &option_w ;
	int i, j, n = 2 ;

	if( in == NULL || len < TR_SETTINGS_BYTES || in[0] != TR_SETTINGS_VERSION || Sys == NULL ) return ;
	memcpy( ow, in + n, sizeof( OPTION_WORK ) ) ;
	n += ( int )sizeof( OPTION_WORK ) ;
	conf_difficulty = ow->difficulty ;
	conf_round_time = ow->round_time ;
	conf_damage_level = ow->damage_level ;
	conf_speed_fix = ow->speed_fix ;
	conf_stereo = ow->stereo ;
	sys_set_load() ;
	for( i = 0 ; i < 2 ; i ++ ){
		for( j = 0 ; j < 6 ; j ++ ){
			button_cfg[i][j] = ( Uint16 )( in[n] | ( in[n + 1] << 8 ) ) ;
			n += 2 ;
		}
	}
	if( in[1] & 1 ){
		tw->dummy_mode = ( Sint8 )in[n ++] ;
		tw->stance = ( Sint8 )in[n ++] ;
		tw->dummy_guard = ( Sint8 )in[n ++] ;
		tw->dummy_air_recover = ( Sint8 )in[n ++] ;
		tw->dummy_change = ( Sint8 )in[n ++] ;
		tw->damage_disp = ( Sint8 )in[n ++] ;
		tw->renda_level = ( Sint8 )in[n ++] ;
		tw->damage_level = ( Sint8 )in[n ++] ;
		tw->game_speed = ( Sint8 )in[n ++] ;
		tw->auto_gauge = ( Sint8 )in[n ++] ;
		tw->delay_hyper_free = ( Sint8 )in[n ++] ;
	}
	if( Sys->home_mode == HOME_TRAINING ){
		/* training's own rules over what sys_set_load put there, as the menu's training start sets them after it
		   (home_menu.c): no speed prompt and no timer at the select, no challenger */
		Sys->no_challenge_flag = -1 ;
		Sys->round_time_no = 3 ;
		Sys->speed_fix = 1 ;
		training_rule_set_host() ;	/* then the training menu's settings */
	}
}

typedef struct TR_MTX {
	float m[16] ;
} TR_MTX ;

static void tr_mtx_unit( TR_MTX *d )
{
	memset( d->m, 0, sizeof( d->m ) ) ;
	d->m[0] = d->m[5] = d->m[10] = d->m[15] = 1.0f ;
}

static void tr_mtx_mul( TR_MTX *d, const TR_MTX *a, const TR_MTX *b )
{
	TR_MTX t ;
	int r, c ;
	for( r = 0 ; r < 4 ; r ++ ){
		for( c = 0 ; c < 4 ; c ++ ){
			t.m[r * 4 + c] = a->m[r * 4] * b->m[c] + a->m[r * 4 + 1] * b->m[4 + c]
			               + a->m[r * 4 + 2] * b->m[8 + c] + a->m[r * 4 + 3] * b->m[12 + c] ;
		}
	}
	*d = t ;
}

static void tr_build_view_proj_conv( TR_MTX *out_full )
{
	VEC3 f, r, u, eye, obj ;
	TR_MTX view, shift, pers, proj, vp, conv ;
	Float len ;
	Sint32 fov_ang, half_fov ;
	Float focal ;
	Float znear = 0.1f, zfar = 12000.0f, aspect = 1.3333334f ;

	eye = scr_work.eye[0] ;
	obj = scr_work.target[0] ;

	f.x = eye.x - obj.x ;
	f.y = eye.y - obj.y ;
	f.z = eye.z - obj.z ;
	len = sqrtf( f.x * f.x + f.y * f.y + f.z * f.z ) ;
	if( len > 0.0f ){
		Float inv = 1.0f / len ;
		f.x *= inv ; f.y *= inv ; f.z *= inv ;
	}
	r.x = f.z ; r.y = 0.0f ; r.z = -f.x ;
	len = sqrtf( r.x * r.x + r.y * r.y + r.z * r.z ) ;
	if( len > 0.0f ){
		Float inv = 1.0f / len ;
		r.x *= inv ; r.y *= inv ; r.z *= inv ;
	} else {
		r.x = 1.0f ;
	}
	u.x = f.y * r.z - f.z * r.y ;
	u.y = f.z * r.x - f.x * r.z ;
	u.z = f.x * r.y - f.y * r.x ;

	tr_mtx_unit( &view ) ;
	view.m[0] = r.x ; view.m[1] = u.x ; view.m[2] = f.x ;
	view.m[4] = r.y ; view.m[5] = u.y ; view.m[6] = f.y ;
	view.m[8] = r.z ; view.m[9] = u.z ; view.m[10] = f.z ;
	view.m[12] = -( eye.x * r.x + eye.y * r.y + eye.z * r.z ) ;
	view.m[13] = -( eye.x * u.x + eye.y * u.y + eye.z * u.z ) ;
	view.m[14] = -( eye.x * f.x + eye.y * f.y + eye.z * f.z ) ;

	if( scr_work.roll != 0 ){
		TR_MTX rz ;
		tr_mtx_unit( &rz ) ;
		rz.m[0] = rz.m[5] = nlCos( scr_work.roll ) ;
		rz.m[1] = nlSin( scr_work.roll ) ;
		rz.m[4] = -rz.m[1] ;
		tr_mtx_mul( &view, &view, &rz ) ;
	}

	tr_mtx_unit( &shift ) ;
	shift.m[13] = scr_work.shift_y ;

	fov_ang = TR_DEG_ANG( scr_work.fov_x ) ;
	half_fov = fov_ang >> 1 ;
	focal = nlTan( half_fov ) ;
	if( fabsf( focal ) < 1e-6f ) focal = 1e-6f ;
	focal = 1.0f / focal ;

	memset( pers.m, 0, sizeof( pers.m ) ) ;
	pers.m[0] = focal ;
	pers.m[5] = aspect * focal ;
	pers.m[10] = ( znear + zfar ) / ( znear - zfar ) ;
	pers.m[11] = -1.0f ;
	pers.m[14] = znear * zfar * 2.0f / ( znear - zfar ) ;

	tr_mtx_mul( &proj, &pers, &shift ) ;
	tr_mtx_mul( &vp, &view, &proj ) ;

	memset( conv.m, 0, sizeof( conv.m ) ) ;
	conv.m[0] = 320.0f ;
	conv.m[5] = -240.0f ;
	conv.m[10] = -0.5f ;
	conv.m[12] = 320.0f ;
	conv.m[13] = 240.0f ;
	conv.m[14] = 0.5f ;
	conv.m[15] = 1.0f ;

	tr_mtx_mul( out_full, &vp, &conv ) ;
}

static int tr_project_point( const TR_MTX *mtx, float x, float y, float z, float *sx, float *sy )
{
	float w = x * mtx->m[3] + y * mtx->m[7] + z * mtx->m[11] + mtx->m[15] ;
	float inv_w ;
	if( w <= 0.001f ) return 0 ;
	inv_w = 1.0f / w ;
	*sx = ( x * mtx->m[0] + y * mtx->m[4] + z * mtx->m[8] + mtx->m[12] ) * inv_w ;
	*sy = ( x * mtx->m[1] + y * mtx->m[5] + z * mtx->m[9] + mtx->m[13] ) * inv_w ;
	return 1 ;
}

static void tr_emit_box( MVC2_TRAINING_SNAPSHOT *out, const TR_MTX *mtx, const PLAYER_WORK *w,
                         const HIT_BOX *b, int is_push, unsigned char kind, unsigned char active,
                         unsigned short flags )
{
	float cx, cy, hw, hh, x0, y0, x1, y1, sx0, sy0, sx1, sy1 ;
	MVC2_TR_BOX *dst ;

	if( out->box_count >= MVC2_TR_MAX_BOXES || b == NULL ) return ;
	if( is_push ){
		cx = w->pos.x + ( w->pl_dir ? -b->x : b->x ) * w->scale.x * 1.6666666f ;
		cy = w->pos.y + b->y * w->scale.y * 2.142857f ;
	} else {
		cx = w->pos.x + ( w->disp_dir ? -b->x : b->x ) * w->scale.x * 1.6666666f ;
		cy = w->pos.y - b->y * w->scale.y * 2.142857f ;
	}
	hw = fabsf( ( float )b->w * w->scale.x * 1.6666666f ) ;
	hh = fabsf( ( float )b->h * w->scale.y * 2.142857f ) ;
	if( hw <= 0.0f && hh <= 0.0f ) return ;

	if( !tr_project_point( mtx, cx - hw, cy + hh, w->pos.z, &sx0, &sy0 ) ) return ;
	if( !tr_project_point( mtx, cx + hw, cy - hh, w->pos.z, &sx1, &sy1 ) ) return ;
	x0 = sx0 < sx1 ? sx0 : sx1 ;
	x1 = sx0 > sx1 ? sx0 : sx1 ;
	y0 = sy0 < sy1 ? sy0 : sy1 ;
	y1 = sy0 > sy1 ? sy0 : sy1 ;

	dst = &out->boxes[out->box_count ++] ;
	dst->x0 = x0 ;
	dst->y0 = y0 ;
	dst->x1 = x1 ;
	dst->y1 = y1 ;
	dst->kind = kind ;
	dst->side = w->pl_no & 1 ;
	dst->work_no = w->work_no < 6 ? w->work_no : 255 ;
	dst->active = active ;
	dst->flags = flags ;
	dst->reserved = 0 ;
}

static int tr_fighter_actionable( const PLAYER_WORK *w )
{
	if( !w->be_flag || w->team_no != 0 || w->vital_new <= 0 || w->ko_flag ) return 0 ;
	if( w->routine_0 != PL_FIGHT || w->routine_1 != PL_NORM ) return 0 ;
	if( w->hit_stop || w->auto_guard_timer || w->guard_timer ) return 0 ;
	switch( w->act_st ){
	case N_STAND :
	case N_WALK :
	case N_JUMP_AIR :
	case N_LAND :
	case N_CROUCH :
	case N_CROUCHING :
	case N_STAND_UP :
	case N_TURN :
	case N_CROUCH_TURN :
	case N_SJUMP_AIR :
	case N_FLY :
	case N_AIR_DASH :
		return 1 ;
	case N_DASH :
		if( w->pl_type == PL_BLACKHEART && !w->cg_prm ) return 0 ;
		return 1 ;
	case N_GUARD :
	case N_AIR_GUARD :
		return w->guard_back_flag >= 0 ? 1 : 0 ;
	default :
		return 0 ;
	}
}

static int tr_dc_snapshot_active_atck( const PLAYER_WORK *w, const FRAME_BOX *fb )
{
	int has_box = ( ( fb->atck_box & BOX_MASK ) != 0 ) || ( fb->atck_box2 != 0 ) ;
	if( !has_box ) return 0 ;
	if( w->cg_atck_flag & CG_ATCK_ALL ) return ( w->cg_atck_flag & CG_ATCK_ON ) ? 1 : 0 ;
	return ( w->atck_flag != 0 ) ? 1 : 0 ;
}

static int dc_training_get_snapshot( MVC2_TRAINING_SNAPSHOT *out )
{
	TR_MTX mtx ;
	int i, s, l ;
	unsigned char proj_atck[6] ;
	int lists[4] = { W_SHL, W_SHL_ST, W_PLS, W_PLS_ST } ;

	if( out == NULL ) return 0 ;
	memset( out, 0, sizeof( *out ) ) ;
	if( Sys == NULL || Sys->scene_no != 2 || vs_sys_work.vs_st != VS_FIGHT ) return 0 ;

	tr_build_view_proj_conv( &mtx ) ;

	out->frame_counter = ( unsigned int )Sys->game_timer0 ;
	out->vs_st = vs_sys_work.vs_st ;
	out->game_stop = vs_sys_work.game_stop ;
	out->paused = pause_work.pause_flag ? 1 : 0 ;
	out->hyper_stop = ( pl_work[0].hyper_stop_flag || pl_work[1].hyper_stop_flag || vs_sys_work.game_stop ) ? 1 : 0 ;

	memset( proj_atck, 0, sizeof( proj_atck ) ) ;
	for( l = 0 ; l < 4 ; l ++ ){
		const PLAYER_WORK *w ;
		for( w = work_top[lists[l]] ; w != NULL ; w = w->behind_w ){
			const FRAME_BOX *fb ;
			int owner ;
			unsigned short no ;
			unsigned char a_live, d_live ;

			if( w->frame_box == NULL || w->hit_box_tbl == NULL || ( !w->atck_flag && !w->dm_flag ) ) continue ;
			fb = w->frame_box ;
			owner = w->work_no < 6 ? w->work_no : 255 ;
			a_live = ( w->atck_flag != 0 && !w->hit_flag ) ? 1 : 0 ;
			d_live = ( w->dm_flag != 0 ) ? 1 : 0 ;

			no = ( unsigned short )( fb->atck_box & BOX_MASK ) ;
			if( no ){
				tr_emit_box( out, &mtx, w, &w->hit_box_tbl[no], 0, MVC2_TR_BOX_PROJ_ATCK, a_live, 0 ) ;
				if( owner < 6 && w->atck_flag != 0 ) proj_atck[owner] = 1 ;
			}
			if( fb->atck_box2 > 0 ){
				no = ( unsigned short )( fb->atck_box2 & BOX_MASK ) ;
				if( no ){
					tr_emit_box( out, &mtx, w, &w->hit_box_tbl[no], 0, MVC2_TR_BOX_PROJ_ATCK, a_live, 0 ) ;
					if( owner < 6 && w->atck_flag != 0 ) proj_atck[owner] = 1 ;
				}
			}
			if( d_live ){
				Sint16 bodies[4] ;
				int b ;
				bodies[0] = fb->body_box0 ;
				bodies[1] = fb->body_box1 ;
				bodies[2] = fb->body_box2 ;
				bodies[3] = ( Sint16 )fb->body_box3 ;
				for( b = 0 ; b < 4 ; b ++ ){
					unsigned short bno = ( unsigned short )( bodies[b] & BOX_MASK ) ;
					if( bno ){
						tr_emit_box( out, &mtx, w, &w->hit_box_tbl[bno], 0, MVC2_TR_BOX_PROJ_HURT, 1,
						             ( unsigned short )( ( ( unsigned short )bodies[b] >> 13 ) & 7 ) ) ;
					}
				}
			}
		}
	}

	for( i = 0 ; i < 6 ; i ++ ){
		const PLAYER_WORK *w = &pl_work[i] ;
		MVC2_TR_FIGHTER *f = &out->fighters[i] ;
		int gb = 0, wb = 0 ;
		int has_box = 0 ;

		f->work_no = ( unsigned char )i ;
		f->side = w->pl_no & 1 ;
		f->team_no = w->team_no ;
		f->char_no = w->pl_type ;
		f->dir = ( signed char )( w->pl_dir ? 1 : 0 ) ;
		f->vital = w->vital_new ;
		f->vital_red = w->vital_red ;
		f->vital_red_wait = w->vital_red_wait ;
		f->active_slot = w->be_flag ? 1 : 0 ;
		f->routine_0 = w->routine_0 ;
		f->routine_1 = w->routine_1 ;
		f->act_st = w->act_st ;
		f->team_type = w->team_type ;
		f->atck_no = w->atck_no ;
		f->cg_atck_flag = w->cg_atck_flag ;
		f->dm_flag = ( unsigned char )w->dm_flag ;
		f->x = w->pos.x ;
		f->y = w->pos.y ;
		f->active_tag_lockout = ( unsigned char )pl_team_active_tag_lockout_get( i ) ;
		f->counter_tag_used = ( unsigned char )pl_team_counter_tag_used_get( i ) ;
		pl_bounce_used_get( i, &gb, &wb ) ;
		f->gb_used = ( unsigned char )gb ;
		f->wb_used = ( unsigned char )wb ;

		if( w->be_flag ){
			f->actionable = ( unsigned char )tr_fighter_actionable( w ) ;
			f->in_hitstop = w->hit_stop ? 1 : 0 ;
			f->in_hitstun = ( w->routine_0 == PL_FIGHT && ( w->routine_1 == PL_DAMAGE || w->routine_1 == PL_CAUGHT ) ) ? 1 : 0 ;
			f->in_blockstun = ( w->routine_0 == PL_FIGHT && w->routine_1 == PL_NORM &&
			                    ( w->act_st == N_GUARD || w->act_st == N_AIR_GUARD ) && w->guard_timer > 0 ) ? 1 : 0 ;
			f->is_attacking = ( w->routine_0 == PL_FIGHT &&
			                    ( w->routine_1 == PL_CATCH ||
			                      w->act_st == N_NML_ATCK || w->act_st == N_SPECIAL ||
			                      w->act_st == N_SUPER || w->act_st == N_CMD_ATCK ||
			                      ( w->act_st == N_CHANGE && w->team_type == 8 ) ) ) ? 1 : 0 ;
			f->has_proj_box = proj_atck[i] ;

			if( w->hit_box_tbl != NULL ){
				if( w->frame_box != NULL ){
					const FRAME_BOX *fb = w->frame_box ;
					Sint16 bodies[4] ;
					int b ;
					unsigned char h_live = w->dm_flag ? 1 : 0 ;
					unsigned char a_live ;

					has_box = tr_dc_snapshot_active_atck( w, fb ) ;
					f->has_atck_box = ( unsigned char )has_box ;
					a_live = ( unsigned char )( ( w->atck_flag != 0 && has_box ) ? 1 : 0 ) ;

					if( ( fb->atck_box & BOX_MASK ) != 0 ){
						tr_emit_box( out, &mtx, w, &w->hit_box_tbl[fb->atck_box & BOX_MASK], 0,
						             MVC2_TR_BOX_ATCK, a_live, ( unsigned short )w->hit_flag ) ;
					}
					if( fb->atck_box2 > 0 ){
						tr_emit_box( out, &mtx, w, &w->hit_box_tbl[fb->atck_box2 & BOX_MASK], 0,
						             MVC2_TR_BOX_ATCK, a_live, ( unsigned short )w->hit_flag ) ;
					} else if( fb->atck_box2 < 0 ){
						unsigned short tno = ( unsigned short )( fb->atck_box2 & BOX_MASK ) ;
						if( tno ){
							tr_emit_box( out, &mtx, w, &w->hit_box_tbl[tno], 0,
							             MVC2_TR_BOX_THROW, a_live, 0 ) ;
						}
					}

					bodies[0] = fb->body_box0 ;
					bodies[1] = fb->body_box1 ;
					bodies[2] = fb->body_box2 ;
					bodies[3] = ( Sint16 )fb->body_box3 ;
					for( b = 0 ; b < 4 ; b ++ ){
						unsigned short bno = ( unsigned short )( bodies[b] & BOX_MASK ) ;
						if( bno ){
							tr_emit_box( out, &mtx, w, &w->hit_box_tbl[bno], 0, MVC2_TR_BOX_HURT, h_live,
							             ( unsigned short )( ( ( unsigned short )bodies[b] >> 13 ) & 7 ) ) ;
						}
					}

					if( fb->catch_box ){
						unsigned short cno = ( unsigned short )( fb->catch_box & BOX_MASK ) ;
						if( cno ){
							unsigned char c_live = ( h_live && !w->change_req && !w->team_no && w->catch_cnt < 2 && !w->routine_1 && !w->catch_ng_timer ) ? 1 : 0 ;
							tr_emit_box( out, &mtx, w, &w->hit_box_tbl[cno], 0, MVC2_TR_BOX_CATCH, c_live, 0 ) ;
						}
					}
					if( fb->catch_box2 > 0 ){
						unsigned short cno = ( unsigned short )( fb->catch_box2 & BOX_MASK ) ;
						if( cno ){
							unsigned char c_live = ( h_live && !w->change_req && !w->team_no && w->catch_cnt < 2 && !w->routine_1 && !w->catch_ng_timer ) ? 1 : 0 ;
							tr_emit_box( out, &mtx, w, &w->hit_box_tbl[cno], 0, MVC2_TR_BOX_CATCH, c_live, 0 ) ;
						}
					}
				}
				if( w->team_no == 0 && w->pl_stance <= STANCE_DOWN ){
					unsigned char p_live = ( !w->push_ng_timer && w->routine_1 != PL_CATCH ) ? 1 : 0 ;
					tr_emit_box( out, &mtx, w, &w->hit_box_tbl[PUSH_BOX + w->pl_stance], 1,
					             MVC2_TR_BOX_PUSH, p_live, 0 ) ;
				}
			}
		}
	}

	for( s = 0 ; s < 2 ; s ++ ){
		MVC2_TR_SIDE *sd = &out->sides[s] ;
		const PLAYER_WORK *pt = vs_sys_work.team_w[s][0] ;
		const PLAYER_WORK *opp = vs_sys_work.team_w[s ^ 1][0] ;
		int lv = 0, m, opp_in_combo = 0, ctags = 0 ;
		float pct ;

		sd->point_work_no = vs_sys_work.team_w[s][0] ? vs_sys_work.team_w[s][0]->work_no : ( unsigned char )s ;
		sd->assist1_work_no = vs_sys_work.team_w[s][1] ? vs_sys_work.team_w[s][1]->work_no : 255 ;
		sd->assist2_work_no = vs_sys_work.team_w[s][2] ? vs_sys_work.team_w[s][2]->work_no : 255 ;

		for( m = 0 ; m < 3 ; m ++ ){
			const PLAYER_WORK *mw = vs_sys_work.team_w[s][m] ;
			if( mw != NULL && mw->vital_new > 0 && !pl_team_counter_tag_used_get( mw->work_no ) ){
				ctags ++ ;
			}
			{
				const PLAYER_WORK *omw = vs_sys_work.team_w[s ^ 1][m] ;
				if( omw != NULL && omw->be_flag && ( omw->routine_1 == PL_DAMAGE || omw->routine_1 == PL_CAUGHT || omw->dm_hit_cnt > 0 ) ){
					opp_in_combo = 1 ;
				}
			}
		}
		if( vs_sys_work.combo_total[s] == 0 && !opp_in_combo ){
			tr_combo_sealed[s] = 1 ;
		}

		sd->counter_tags_left = ( unsigned char )ctags ;
		sd->active_tag_pending = ( unsigned char )pl_team_active_tag_pending_get( s ) ;
		sd->hyper_chain_cnt = ( unsigned char )vs_sys_work.hyper_chain_cnt[s] ;
		sd->combo_count = vs_sys_work.combo_total[s] ;
		sd->combo_damage = ( short )tr_combo_dmg[s] ;
		sd->last_hit_damage = ( short )tr_last_dmg[s] ;
		sd->last_hit_chip = tr_last_chip[s] ;
		sd->gauge = vs_sys_work.gauge[s] ;
		sd->gauge_level = vs_sys_work.gauge_level[s] ;

		if( opp != NULL ){
			lv = opp->dm_hit_cnt ;
			if( lv < 0 ) lv = 0 ;
			if( lv > 19 ) lv = 19 ;
		}
		pct = ( float )dm_hit_rate_tbl[0][lv] / 32.0f * 100.0f ;
		if( pt != NULL && pt->v_combi_cnt >= 2 ) pct *= 0.875f ;
		sd->damage_scale_pct = ( short )( pct + 0.5f ) ;
	}

	return 1 ;
}

const MVC2_TRAINING_API dc_training_api = {
	dc_training_state,
	dc_training_get_points,
	dc_training_request_reset,
	dc_training_reset_pending,
	stream_is_playing,
	stream_started_count,
	dc_training_side_idle,
	dc_training_get_settings,
	dc_training_set_settings,
	dc_training_get_snapshot,
} ;
#endif
#endif
