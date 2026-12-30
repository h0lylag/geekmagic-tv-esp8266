#ifndef BUTTON_H
#define BUTTON_H

enum ButtonPress {
    BUTTON_NONE,
    BUTTON_SHORT,
    BUTTON_LONG
};

void buttonInit();
ButtonPress buttonUpdate(); // Call often from loop(). Tells about a press when the button is released.

#endif
