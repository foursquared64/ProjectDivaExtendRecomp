#ifndef DIVA_HOST_SETTINGS_H
#define DIVA_HOST_SETTINGS_H

/* These run on the watchdog thread, which owns both host windows. */
void host_settings_start(const char *data_dir);
void host_settings_poll(void);

#endif
