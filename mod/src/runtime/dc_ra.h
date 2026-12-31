/* dc_ra.h - RetroAchievements for Dino Crisis ME (13.12.2026, dc_ra.cpp). */
#ifndef DC_RA_H
#define DC_RA_H

#ifdef __cplusplus
extern "C" {
#endif

/* once at the start, after dc_user.cfg is read: the disc image's path in UTF-8 (the set is found by its hash);
 * signs in with the saved token, if there is one */
void dc_ra_init(const char* disc_path_utf8);
/* every emulated frame (the PS1's vblank): the answers of the server, then the set's check of this frame */
void dc_ra_vblank(void);
/* every pass of the host loop: the answers of the server, and the keep-alive while the game stands (menus) */
void dc_ra_pump(void);
/* the menu row RetroAchievements: signed out - the sign-in window; signed in - sign out (asks first) */
void dc_ra_account_action(void);
int dc_ra_signed_in(void);
/* the rows are shown: RetroAchievements are in this build and not turned off (DC_RA=0) */
int dc_ra_enabled(void);
/* the menu row Achievement Notifications (ra.notify) */
float dc_ra_notify_get(void);
void dc_ra_notify_set(float v);
/* the cards of RetroAchievements (an unlock, the set's start, the progress...): every present path calls it last, on the
 * output's own pixels - it sets the renderer's logical size aside for the drawing and puts it back */
struct SDL_Renderer;
void dc_ra_overlay_draw(struct SDL_Renderer* r);

#ifdef __cplusplus
}
#endif

#endif
