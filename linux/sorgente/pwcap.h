#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// data: the frame's pixels (stride bytes per row, 4 bytes per pixel); bgr: byte order B,G,R,x (else R,G,B,x);
// cx..ch: the part of the frame that holds the window
typedef void (*pwcap_frame_cb)(void* user, const uint8_t* data, int w, int h, int stride, int bgr, int cx, int cy,
                               int cw, int ch);
// state: 1 streaming, 2 paused, 0 ended or failed, 3 connecting
typedef void (*pwcap_state_cb)(void* user, int state, const char* text);
int pwcap_open(int fd, unsigned node, pwcap_frame_cb onFrame, pwcap_state_cb onState, void* user);   // loop fd or -1
void pwcap_iterate(void);
void pwcap_set_active(int on);
int pwcap_is_open(void);
void pwcap_close(void);
#ifdef __cplusplus
}
#endif
