/*
 * naomi_pd.c  The arcade program's Shinobi controller calls. Its controls come through the JVS; only with the
 * test menu's VMS mode on (an EEPROM can hold it) does it ask Shinobi for pads, memory cards and vibration
 * packs, and the port has none of them: no socket holds a device.
 */

#include "shinobi.h"
#include "naomi_host.h"

/* the game keeps these objects' addresses, so they sit in a fixed slot (host_handles.c) */
static struct pd_objects {
    PDS_PERIPHERALINFO none_info;
    PDS_PERIPHERAL none;
} pd_fallback, *pd;

static struct pd_objects* pd_get(void) {
    if (pd == NULL) {
        pd = host_handle_slot(HOST_SLOT_PD_ARCADE, sizeof *pd, &pd_fallback);
        pd->none.off = 0xFFFFFFFF;
        pd->none.info = &pd->none_info;
    }
    return pd;
}

PDS_PERIPHERAL* pdGetPeripheral(Uint32 port) {
    struct pd_objects* o = pd_get();
    (void)port;
    host_handle_note(&o->none);
    host_handle_note(&o->none_info);
    return &o->none;
}

PDS_PERIPHERALINFO* pdGetPeripheralInfo(Uint32 port) {
    (void)port;
    return &pd_get()->none_info;
}
