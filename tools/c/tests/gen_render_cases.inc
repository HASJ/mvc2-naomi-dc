/* Pure merge cases from AirborneAdvantageMergeTests and ComputedColumnNoteTests. */
{
    .computed = {"10", "3", "-", "-", "-"}, .measured = {"10", "20", "0", "+18", "+13"},
    .note = "keep_act,keep_rec,until_land", .dashed = DASH_REC | DASH_HIT | DASH_BLK,
    .shown = {"10", "-", "-", "+18", "+13"},
},
{
    .computed = {"10", "3", "-", "-", "-"}, .measured = {"10", "3", "0", "+18", "+13"},
    .note = "keep_rec", .dashed = DASH_REC | DASH_HIT | DASH_BLK,
    .shown = {"10", "3", "-", "+18", "+13"},
},
{
    .computed = {"5", "4", "9", "-", "-"}, .measured = {"5", "4", "9", "+3", "+1"},
    .dashed = DASH_HIT | DASH_BLK, .shown = {"5", "4", "9", "+3", "+1"},
},
{
    .computed = {"5", "4", "9", "-", "-"}, .measured = {"5", "4", "12", "+3", "+1"},
    .dashed = DASH_HIT | DASH_BLK, .shown = {"5", "4", "12", "+3", "+1"}, .deltas = "{\"rec\": 3}",
},
{
    .computed = {"5", "4", "9", "-", "-"}, .measured = {"5", "4", "9", "+3", "+1"},
    .shown = {"5", "4", "9", "+3", "+1"}, .deltas = "{\"hit\": null, \"blk\": null}",
},
{
    .computed = {"5", "4", "9", "KD", "-"}, .measured = {"5", "4", "9", "HKD", "+1"},
    .dashed = DASH_BLK, .shown = {"5", "4", "9", "HKD", "+1"}, .deltas = "{\"hit\": null}",
},
{
    .computed = {"5", "4", "-", "-", "-"}, .measured = {"5", "4", "0", "+3", "+1"},
    .dashed = DASH_REC | DASH_HIT | DASH_BLK, .shown = {"5", "4", "0", "+3", "+1"},
},
{
    .computed = {"5", "4", "-", "-", "-"}, .measured = {"5", "6", "7", "+3", "+1"},
    .dashed = DASH_REC | DASH_HIT | DASH_BLK, .shown = {"5", "6", "7", "+3", "+1"}, .deltas = "{\"act\": 2}",
},
{
    .computed = {"5", "4", "9", "-", "-"}, .measured = {"5", "4", "12", "+3", "+1"},
    .dashed = DASH_REC | DASH_HIT | DASH_BLK, .shown = {"5", "4", "12", "+3", "+1"}, .deltas = "{\"rec\": 3}",
},
{
    .computed = {"6", "3", "9", "-", "-"}, .measured = {"6", "3", "0", "+2", "+1"},
    .note = "keep_rec", .dashed = DASH_HIT | DASH_BLK, .shown = {"6", "3", "9", "+2", "+1"}, .prop = "Calc:Rec",
},
{
    .computed = {"10", "3", "-", "KD", "-"}, .measured = {"10", "20", "0", "-", "-"},
    .note = "keep_act,until_land,keep_rec", .dashed = DASH_REC | DASH_BLK,
    .shown = {"10", "-", "-", "KD", "-"}, .prop = "Calc:Hit",
},
{
    .computed = {"5", "4", "8", "+1", "-2"}, .measured = {"0", "0", "0", "-", "-"},
    .note = "keep_st,keep_act,keep_rec", .shown = {"5", "4", "8", "+1", "-2"}, .prop = "Calc:St/Act/Rec/Hit/Blk",
},
{
    .computed = {"6", "3", "9", "+1", "-1"}, .measured = {"6", "3", "9", "-", "-"},
    .note = "whiffed,unblocked", .shown = {"6", "3", "9", "+1", "-1"}, .prop = "Calc:Hit/Blk",
},
{
    .computed = {"6", "3", "9", "+1", "-1"}, .measured = {"6", "3", "9", "+4", "-"},
    .note = "unblocked", .shown = {"6", "3", "9", "+4", "-1"}, .prop = "Calc:Blk", .deltas = "{\"hit\": 3}",
},
{
    .computed = {"6", "3", "9", "+1", "-1"}, .measured = {"6", "3", "9", "+4", "-3"},
    .shown = {"6", "3", "9", "+4", "-3"}, .deltas = "{\"hit\": 3, \"blk\": -2}",
},
{
    .computed = {"6", "3", "9", "-", "-"}, .measured = {"6", "3", "9", "-", "-"},
    .note = "whiffed", .shown = {"6", "3", "9", "-", "-"},
},
{
    .computed = {"6", "3", "9", "Dizzy/KD", "-1"}, .measured = {"6", "3", "9", "-", "-3"},
    .note = "whiffed", .shown = {"6", "3", "9", "Dizzy/K", "-3"}, .prop = "Calc:Hit",
    .deltas = "{\"hit\": null, \"blk\": -2}",
},
