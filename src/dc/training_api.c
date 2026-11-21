#ifdef HOST_PORT
#ifdef TARGET_DC
#include "player.h"
#include "mvc2_training_api.h"

#define TR_CLOSE_GAP 120.0f

extern void training_restart_host( void ) ;
extern Uint32 stream_started_count( void ) ;
extern Sint32 stream_is_playing( void ) ;
extern void scr_eye_x_set( int no, int spd ) ;
extern void scr_target_x_set( int no, int spd ) ;
extern void scr_edge_set( void ) ;
extern void sys_set_load( void ) ;
extern void training_rule_set_host( void ) ;

static int tr_req = 0 ;
static int tr_swap = 0 ;
static int tr_place_pending = 0 ;
static int tr_seen_not_fight = 0 ;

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
} ;
#endif
#endif
