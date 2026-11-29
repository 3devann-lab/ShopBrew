#include "ui/kbd.h"

bool kbd_input(const char* hint, const char* initial, char* out, size_t n, bool multiline) {
    SwkbdState kb;
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, (int)n - 1);
    swkbdSetHintText(&kb, hint ? hint : "");
    if (initial) swkbdSetInitialText(&kb, initial);
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    if (multiline) swkbdSetFeatures(&kb, SWKBD_MULTILINE);
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, "Cancel", false);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, "OK", true);
    SwkbdButton b = swkbdInputText(&kb, out, n);
    return b == SWKBD_BUTTON_RIGHT || b == SWKBD_BUTTON_CONFIRM;
}
