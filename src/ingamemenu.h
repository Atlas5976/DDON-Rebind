#ifndef PADBIND_INGAMEMENU_H
#define PADBIND_INGAMEMENU_H

void ingamemenu_start(const char *log_path);
int ingamemenu_captures_input(void);
/* Safe from any thread; the menu thread opens the list on its next pass. */
void ingamemenu_request_open(void);

#endif
