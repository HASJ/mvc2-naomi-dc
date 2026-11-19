#ifdef HOST_PORT
#ifdef TARGET_DC
#include "player.h"
#include "mvc2_training_api.h"

static void dc_training_request_reset( int place, int swap )
{
	( void )place ;
	( void )swap ;
}

static int dc_training_reset_pending( void )
{
	return 0 ;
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
		}
	}
	out->stage_left = scr_work.stage_left ;
	out->stage_right = scr_work.stage_right ;
}

const MVC2_TRAINING_API dc_training_api = {
	dc_training_state,
	dc_training_get_points,
	dc_training_request_reset,
	dc_training_reset_pending,
} ;
#endif
#endif
