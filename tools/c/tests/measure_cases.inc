/* Literals from MeasureRunnerTests and MergeResultsTests. */
static const char jobs[] = GEN_JOB_MAGIC "\n"
    "CHAR\t00\tRyu\n"
    "JOB\tnorm_5lp\tNORM\t5LP\tauto\tclose\n"
    "JOB\tnorm_5mp\tNORM\t5MP\tauto\tclose\n"
    "\n"
    "CHAR\t05\tStrider\n"
    "JOB\tnorm_5lp\tNORM\t5LP\tauto\tclose\n";

static const char old_results[] = GEN_RES_MAGIC "\n"
    "RES\t05\tnorm_5lp\tOK\t1\t1\t1\t1\t+0\t+0\t\n"
    "RES\t00\tnorm_5lp\tOK\t3\t2\t2\t7\t+4\t+3\t\n";

static const char new_results[] = GEN_RES_MAGIC "\n"
    "RES\t00\tnorm_5lp\tNO_ATTACK\t-\t-\t-\t-\t-\t-\tno_hitbox\n";

static const char merged_results[] = GEN_RES_MAGIC "\n"
    "RES\t00\tnorm_5lp\tNO_ATTACK\t-\t-\t-\t-\t-\t-\tno_hitbox\n"
    "RES\t05\tnorm_5lp\tOK\t1\t1\t1\t1\t+0\t+0\t\n";

static const char fake_result[] = GEN_RES_MAGIC "\n"
    "RES\t00\tnorm_5lp\tOK\t3\t2\t2\t7\t+4\t+3\t\n";

/* subprocess stderr is stripped as a whole before the last line is selected. */
static const char batch_stderr[] = " \r\nfirst line\r\n  last diagnostic \t\r\n ";
