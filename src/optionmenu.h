#ifndef OPTIONMENU_H
#define OPTIONMENU_H

/* Adds the "Button Config" row under Controller Calibration in System
 * Config > Input and opens the addon's menu when its button is pressed. */
void optionmenu_install(void (*log)(const char *line));

#endif
