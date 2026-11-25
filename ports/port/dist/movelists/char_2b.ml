MVC2ML 1
CHAR	2b	Sabretooth	full
ASSIST	alpha	Berserker Claw (H)	Expansion	Berserker Claw X	Pos:+384,Dmg:18,Mid,KD
ASSIST	beta	Birdie (L)	Projectile	Hyper Birdie	Pos:+80,Dmg:6,Mid,Projectile
ASSIST	gamma	Crouching HP (H)	Launcher	Hyper Birdie	Pos:-48,Dmg:14,Mid,Launch
TRAIT	Berserker Claw (236+P) is a ground dash of 20 frames (LP) or 32 (HP) that ends early if guarded, then hops back.
TRAIT	Birdie (63214+K) sends out a helper effect; Hyper Birdie (63214+KK) does the same and is held until that effect is gone.
TRAIT	Wild Fang (63214+P) is a leap that throws the opponent if it catches them.
TRAIT	Berserker Claw X (236+PP) is a rush that becomes a run of blows if it hits; Weapon X Rush (623+PP) is a leap that drags a caught opponent along the ground, hitting.
TRAIT	His throw needs a stick direction and a punch above light, and also works in the air when he is high enough.
MOVE	NORM	Stand LP	5LP	5	11(4)	8	+4	-6	M	
MOVE	NORM	Stand MP	5MP	9	2	22	+1	-4	M	Calc:Act/Rec
MOVE	NORM	Stand HP	5HP	11	20(4)	20	Launch	+2	M	
MOVE	NORM	Stand LK	5LK	6	2	12	+4	+3	M	
MOVE	NORM	Stand MK	5MK	8	4	19	+4	-1	M	Calc:Act/Rec
MOVE	NORM	Stand HK	5HK	10	4	23	+2	-5	M	
MOVE	NORM	Crouch LP	2LP	5	2	11	+3	+2	M	
MOVE	NORM	Crouch MP	2MP	9	2	22	+1	-4	M	Calc:Act/Rec
MOVE	NORM	Crouch HP	2HP	11	4	19	Launch	+2	M	Launcher
MOVE	NORM	Crouch LK	2LK	5	2	12	+4	+3	M	Low
MOVE	NORM	Crouch MK	2MK	8	4	21	+0	-5	M	Low,Calc:Act/Rec
MOVE	NORM	Crouch HK	2HK	11	7	30	KD	-16	M	Low
MOVE	NORM	Jump LP	j.LP	5	6	9	+11	+10	M	Overhead
MOVE	NORM	Jump MP	j.MP	8	4	13	-	-	C	Overhead
MOVE	NORM	Jump HP	j.HP	12	4	15	+18	+13	M	Overhead,AirFin
MOVE	NORM	Jump LK	j.LK	5	8	12	+11	+10	M	Overhead
MOVE	NORM	Jump MK	j.MK	9	4	17	-	-	C	Overhead
MOVE	NORM	Jump HK	j.HK	11	4	17	+17	+10	M	Overhead,AirFin
MOVE	SPEC	Berserker Claw (LP)	236+LP	11	10	32	KD	-15	M	
MOVE	SPEC	Berserker Claw (HP)	236+HP	19	32	-	KD	-15	M	Calc:Act
MOVE	SPEC	Birdie (LK)	63214+LK	-	-	52	-	-	M	Projectile
MOVE	SPEC	Birdie (HK)	63214+HK	-	-	52	-	-	M	Projectile
MOVE	SPEC	Wild Fang	63214+P	17	28	16	HKD	-20	M	Invuln
MOVE	HYPER	Berserker Claw X	236+PP	34	101(37)	-	KD	-28	M	
MOVE	HYPER	Hyper Birdie	63214+KK	49	1	181	-20	-25	M	Projectile
MOVE	HYPER	Weapon X Rush	623+PP	35	31	23	KD	-25	M	
NOTE	Berserker Claw (HP): recovery continues in a later state, so it is not listed
NOTE	Berserker Claw X: recovery continues in a later state, so it is not listed
